// NugMail: email for Nugget Linux on the 68030 Macs and up -- IMAP to read
// and organize (folders; move, archive, delete, flag, read and unread),
// SMTP to send (new, reply, reply all, forward); HTML mail shown plainly
// (bold, links, quotes, lists; no styles, colors or pictures), or opened in
// Dillo whole.
//
// A native app of the desktop's (nugui on the SDK: drawn as the desktop
// draws its own, only what changes drawn again). The servers are talked to
// by one worker thread (imap.cxx, smtp.cxx, net.c: TLS by mbedTLS, as
// Dillo's) -- a handshake's arithmetic takes seconds on a 16 MHz 68030, and
// the window answers meanwhile. Jobs go to it as a pair of functions: what
// it does there, then what's done with that here, the window's thread (a
// byte down a pipe the app watches).
//
// The account: Gmail, iCloud, Yahoo, AOL, Fastmail, Zoho, GMX or mail.com
// (each with an app password, as they ask), or any IMAP server -- kept in
// /hd/NugPrefs/NugMail (or ~/.nugmail), readable by root alone.
//
// Keys: W and S (or the arrows) up and down the messages, D or Return to
// open one in its own window, Space to page through the one shown, Delete
// to delete it.
#include "nugui.h"
#include "rich.h"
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
#include <time.h>
#include <sys/stat.h>
#include "imap.h"
#include "smtp.h"
#include "mime.h"

using namespace nui;

#define VERSION "2.0"
#define PAGE 60			// (messages fetched at a time)

static const char *ABOUT =
	"NugMail " VERSION "\n"
	"Email for Nugget Linux: IMAP to read and\n"
	"organize, SMTP to send. Gmail, iCloud, Yahoo,\n"
	"AOL, Fastmail, Zoho, GMX, mail.com (each with\n"
	"an app password), or any IMAP server.\n"
	"\n"
	"TLS by Mbed TLS, its curves and RSA in\n"
	"68030 code of our own. HTML mail shown\n"
	"plainly, or in Dillo whole.";

static const char *HELP =
	"NugMail\n"
	"File > Account Settings... sets up your mail. Pick a folder at the top right.\n"
	"Click a message to read it below; double-click it (or D, or Return) to open it\n"
	"in a window of its own. Space pages through it; links open in Dillo.\n"
	"Keys: W and S move up and down the messages, Delete deletes. New mail is\n"
	"looked for every five minutes, and with Get Mail (Command-G).";

// ---- the account ----

struct Account {
	string name, email, user, pass, imap_host, smtp_host;
	int imap_port, imap_sec, smtp_port, smtp_sec;	// (sec: 0 none, 1 TLS, 2 STARTTLS)
	string provider;				// (a PROVIDERS name: "Other" else)
	bool verify;
	Account() : imap_port(993), imap_sec(1), smtp_port(465), smtp_sec(1), provider("Gmail"), verify(true) {}
	bool gmail() const { return strcasestr(imap_host.c_str(), "gmail.com") != NULL; }
	// the password as sent: Google shows an app password in groups of four
	// ("abcd efgh ijkl mnop"); its IMAP takes it so, its SMTP refuses it
	// (5.7.8) -- the spaces were never part of it
	string login_pass() const
	{
		if (!gmail() && !strcasestr(smtp_host.c_str(), "gmail.com"))
			return pass;
		string p;
		for (size_t i = 0; i < pass.size(); i++)
			if (pass[i] != ' ')
				p += pass[i];
		return p;
	}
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
			       wacct.user.empty() ? wacct.email : wacct.user, wacct.login_pass()))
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

static Window *win;
static List *list;
static TextView *view;
static Label *statusbar;
static Popup *folder_ch;
static Button *b_reply, *b_replyall, *b_archive, *b_delete;

static vector<Folder> folders;
static vector<int> folder_items;	// (the pop-up's items: their folders)
static string cur;			// (the folder shown: its server name)
static vector<MsgInfo> msgs;		// (newest first)
static unsigned low_seq;		// (the oldest fetched's number: older ones below)
static unsigned shown_uid;
static string last_status;

struct Shown {
	vector<Para> paras;	// (as shown)
	string text;		// (for a reply's quoting)
	string orig;		// (the HTML as it came: Dillo's)
	vector<Part> atts;
};
static std::map<unsigned, Shown> cache;	// (the folder's, by UID)

// a message open in a window of its own
struct MsgWin {
	Window *w;
	TextView *v;
	unsigned uid;
	string folder;
};
static vector<MsgWin *> msgwins;

static void status(const string &s)
{
	last_status = s;
	busy_show();
}

static void busy_show()
{
	string l = last_status;
	if (pending && l.empty())
		l = "Working...";
	statusbar->set(l);
}

static void say_failed(const string &what, const string &why)
{
	status(what + ": " + why);
	if (getenv("NUGMAIL_TEST")) {
		fprintf(stderr, "FAILED: %s: %s\n", what.c_str(), why.c_str());
		return;
	}
	alert(what + ".\n" + why);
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

static const Folder *archive_folder()
{
	return acc.gmail() ? folder_by_special("\\All") : folder_by_special("\\Archive");
}

static bool is_sent_like()
{
	const Folder *f = folder_named(cur);
	return f && (f->special == "\\Sent" || f->special == "\\Drafts");
}

static int msg_index(unsigned uid)
{
	for (size_t i = 0; i < msgs.size(); i++)
		if (msgs[i].uid == uid)
			return (int)i;
	return -1;
}

// the message the menus act on: the front window's own, else the list's
static MsgInfo *selected_msg()
{
	App &a = App::get();
	for (size_t i = 0; i < msgwins.size(); i++)
		if (msgwins[i]->w == a.front) {
			if (msgwins[i]->folder != cur)
				return NULL;
			int k = msg_index(msgwins[i]->uid);
			return k < 0 ? NULL : &msgs[k];
		}
	int v = list->cur;
	if (v < 0 || v >= (int)msgs.size() || !list->picked(v))
		return NULL;
	return &msgs[v];
}

// ---- the list of messages ----

static string list_cell(int r, int c)
{
	if (r >= (int)msgs.size())
		return c == 3 ? "(older messages: click to get them)" : "";
	const MsgInfo &m = msgs[r];
	switch (c) {
	case 0: return m.flagged ? "!" : m.answered ? "<" : m.seen ? "" : "\xe2\x80\xa2";
	case 1: return short_date(m.when);
	case 2: {
		vector<Addr> a = parse_addrs(is_sent_like() ? m.to : m.from);
		string who = a.empty() ? "" : addr_show(a[0]);
		return is_sent_like() ? "To: " + who : who;
	}
	default:
		return m.subject.empty() ? "(no subject)" : m.subject;
	}
}

static void list_fill()
{
	list->sel.clear();
	list->cur = -1;
	list->changed();
	int k = msg_index(shown_uid);
	if (k >= 0)
		list->select(k);
}

static void list_row(int i)
{
	if (i >= 0 && i < (int)msgs.size())
		list->changed_row(i);
}

static void title_set()
{
	const Folder *f = folder_named(cur);
	win->title("NugMail" + (f ? ": " + folder_show(*f) : string()));
}

static void view_say(const string &s)
{
	vector<Para> ps(1);
	ps[0].spans.push_back(Span{ s, 0, "" });
	view->set(ps);
}

static void view_blank()
{
	char b[120];
	snprintf(b, sizeof b, "%u message%s.", (unsigned)msgs.size(), msgs.size() == 1 ? "" : "s");
	if (msgs.empty())
		view->set(vector<Para>());
	else
		view_say(b);
	shown_uid = 0;
}

static void folder_load(const string &name);
static void message_show(unsigned uid);
static void buttons_update();

// ---- folders ----

static void folder_menu_fill()
{
	vector<string> names;
	folder_items.clear();
	int sel = -1;
	for (size_t i = 0; i < folders.size(); i++) {
		if (folders[i].noselect)
			continue;
		if (folders[i].name == cur)
			sel = names.size();
		names.push_back(folder_show(folders[i]));
		folder_items.push_back(i);
	}
	folder_ch->set_items(names, sel);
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
			buttons_update();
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
	list->top = 0;
	list_fill();
	view->set(vector<Para>());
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

static void check_timer()
{
	if (!pending && !cur.empty() && !acc.email.empty())
		mail_get(true);
	App::get().after(300000, check_timer);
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

static string addrs_show(const string &h)
{
	vector<Addr> a = parse_addrs(h);
	string r;
	for (size_t i = 0; i < a.size(); i++) {
		if (i)
			r += ", ";
		r += a[i].name.empty() ? a[i].mbox : a[i].name + " <" + a[i].mbox + ">";
	}
	return r;
}

static void head_line(vector<Para> &ps, const char *label, const string &v)
{
	Para p;
	p.spans.push_back(Span{ string(label) + " ", S_BOLD, "" });
	p.spans.push_back(Span{ v, 0, "" });
	ps.push_back(p);
}

// (the worker's: the message's parts fetched, made into what's shown)
static bool message_fetch(unsigned uid, const MsgInfo &m, Shown &s)
{
	Part top;
	if (!imap.structure(uid, top))
		return false;
	vector<Part> show;
	collect(top, show, s.atts);
	vector<Para> &ps = s.paras;
	head_line(ps, "From:", addrs_show(m.from));
	if (!m.to.empty())
		head_line(ps, "To:", addrs_show(m.to));
	if (!m.cc.empty())
		head_line(ps, "Cc:", addrs_show(m.cc));
	head_line(ps, "Date:", m.date);
	head_line(ps, "Subject:", m.subject.empty() ? "(no subject)" : m.subject);
	if (!s.atts.empty()) {
		Para p;
		p.spans.push_back(Span{ "Attached: ", S_BOLD, "" });
		for (size_t i = 0; i < s.atts.size(); i++) {
			const Part &a = s.atts[i];
			string nm = a.name.empty() ? a.type + "/" + a.subtype : a.name;
			if (i)
				p.spans.push_back(Span{ ", ", 0, "" });
			p.spans.push_back(Span{ nm, S_LINK, "att:" + a.id });
			p.spans.push_back(Span{ " (" + size_show(a.size * 3 / 4 > 0 && a.enc == "base64" ? a.size * 3 / 4 : a.size) + ")", 0, "" });
		}
		ps.push_back(p);
	}
	Para rule;
	rule.rule = true;
	rule.space = 2;
	ps.push_back(rule);
	string text;
	bool any = false;
	for (size_t i = 0; i < show.size(); i++) {
		string raw;
		if (!imap.body_part(uid, show[i].id, raw))
			return false;
		string t = to_utf8(cte_decode(raw, show[i].enc), show[i].charset);
		if (any)
			ps.push_back(rule);
		size_t was = ps.size();
		if (show[i].subtype == "html") {
			s.orig += t;
			html_paras(t, ps);
			text += html_to_text(t) + "\n";
		} else {
			text_paras(t, ps);
			text += t + "\n";
		}
		if (ps.size() > was) {
			ps[was].space = 4;
			any = true;
		}
	}
	if (!any) {
		Para p;
		p.space = 4;
		p.spans.push_back(Span{ "(nothing to show)", 0, "" });
		ps.push_back(p);
	}
	s.text = text;
	return true;
}

static void msgwin_set(unsigned uid, const Shown &s)
{
	for (size_t i = 0; i < msgwins.size(); i++)
		if (msgwins[i]->uid == uid && msgwins[i]->folder == cur)
			msgwins[i]->v->set(s.paras);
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
		view->set(c->second.paras);
		return;
	}
	view_say("Getting the message...");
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
					view_say("Couldn't get the message: " + *err);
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
					view->set(s->paras);
				msgwin_set(uid, *s);
			}
		}
		delete s;
		delete err;
	});
}

static void link_open(const string &u);

// a message in a window of its own (a double-click, D, Return)
static void message_window(unsigned uid)
{
	int k = msg_index(uid);
	if (k < 0)
		return;
	for (size_t i = 0; i < msgwins.size(); i++)
		if (msgwins[i]->uid == uid && msgwins[i]->folder == cur) {
			// (already open: to the front, closed and opened again where it was)
			return;
		}
	MsgWin *mw = new MsgWin;
	mw->uid = uid;
	mw->folder = cur;
	string t = msgs[k].subject.empty() ? "(no subject)" : msgs[k].subject;
	if (t.size() > 60)
		t = t.substr(0, 57) + "...";
	mw->w = new Window(470, 250, t, NUG_GROW);
	nug_min_size(mw->w->id, 240, 120);
	mw->v = new TextView(mw->w, 0, 0, 470, 250);
	mw->v->anchor = A_ALL;
	mw->v->on_link = link_open;
	mw->w->on_close = [mw] {
		for (size_t i = 0; i < msgwins.size(); i++)
			if (msgwins[i] == mw)
				msgwins.erase(msgwins.begin() + i);
		Window *w = mw->w;
		delete mw;
		App::get().after(0, [w] { delete w; });
		return true;
	};
	mw->w->set_focus(mw->v);
	msgwins.push_back(mw);
	std::map<unsigned, Shown>::iterator c = cache.find(uid);
	if (c != cache.end())
		mw->v->set(c->second.paras);
	else {
		vector<Para> ps(1);
		ps[0].spans.push_back(Span{ "Getting the message...", 0, "" });
		mw->v->set(ps);
		if (shown_uid != uid) {
			list->select(k);
			message_show(uid);
		}
	}
}

// ---- organizing ----

static void msg_remove_shown(unsigned uid)
{
	int i = msg_index(uid);
	if (i < 0)
		return;
	msgs.erase(msgs.begin() + i);
	cache.erase(uid);
	for (size_t k = 0; k < msgwins.size(); k++)
		if (msgwins[k]->uid == uid && msgwins[k]->folder == cur) {
			MsgWin *mw = msgwins[k];
			mw->w->close();
			mw->w->on_close();
			break;
		}
	// (the next one shown: as Mail does)
	shown_uid = 0;
	list_fill();
	if (!msgs.empty()) {
		int k = i < (int)msgs.size() ? i : (int)msgs.size() - 1;
		list->select(k);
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
	if (!getenv("NUGMAIL_TEST") && !ask("Delete this message for good?", "Cancel", "Delete"))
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
	const Folder *ar = archive_folder();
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
	list_row(msg_index(uid));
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
	Window *w;
	Field *to, *cc, *subj;
	TextEdit *ed;
	Button *send_b;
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
	Window *w = c->w;
	w->close();
	delete c;
	App::get().after(0, [w] { delete w; });	// (not from inside its own event)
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
		alert("Who is it to? Fill in To: first.");
		c->w->set_focus(c->to);
		return;
	}
	vector<string> rcpts;
	for (size_t i = 0; i < to.size(); i++)
		rcpts.push_back(to[i].mbox);
	for (size_t i = 0; i < cc.size(); i++)
		rcpts.push_back(cc[i].mbox);
	for (size_t i = 0; i < rcpts.size(); i++)
		if (rcpts[i].find('@') == string::npos) {
			alert("\"" + rcpts[i] + "\" isn't an email address.");
			return;
		}
	string body = c->ed->text;
	string from = acc.name.empty() ? acc.email
		     : header_encode(acc.name) == acc.name ? "\"" + acc.name + "\" <" + acc.email + ">"
							       : header_encode(acc.name) + " <" + acc.email + ">";
	string m = "Date: " + rfc_date(time(NULL)) + "\r\nFrom: " + from + "\r\n";
	if (!c->to->value().empty())
		m += "To: " + c->to->value() + "\r\n";
	if (!c->cc->value().empty())
		m += "Cc: " + c->cc->value() + "\r\n";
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
	c->send_b->enable(false);
	c->w->title("Sending...");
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
			       a.login_pass(), a.email, rcpts, m, *err))
			return;
		if (!sent_name.empty())
			with("", [&] { return imap.append(sent_name, "\\Seen", m); });
		if (ruid && !rfolder.empty())
			with(rfolder, [&] { return imap.store(ruid, true, "\\Answered"); });
	}, [c, err, ruid, rfolder] {
		if (!err->empty()) {
			c->sending = false;
			c->send_b->enable(true);
			c->w->title("New Message");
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

static Compose *compose_open(const string &to, const string &cc, const string &subj, const string &body)
{
	Compose *c = new Compose;
	c->reply_uid = 0;
	c->sending = false;
	int W = 470, H = 250, L = 64;
	c->w = new Window(W, H, "New Message", NUG_GROW);
	nug_min_size(c->w->id, 300, 160);
	Label *l;
	l = new Label(c->w, 4, 6, L - 10, 20, "To:", 1);
	c->to = new Field(c->w, L, 6, W - L - 90, 20, 2048);
	c->send_b = new Button(c->w, W - 74, 6, 66, 20, "Send");
	l = new Label(c->w, 4, 30, L - 10, 20, "Cc:", 1);
	c->cc = new Field(c->w, L, 30, W - L - 8, 20, 2048);
	l = new Label(c->w, 4, 54, L - 10, 20, "Subject:", 1);
	(void)l;
	c->subj = new Field(c->w, L, 54, W - L - 8, 20, 1024);
	c->ed = new TextEdit(c->w, 0, 80, W, H - 80);
	c->to->anchor = c->cc->anchor = c->subj->anchor = A_LEFT | A_RIGHT | A_TOP;
	c->send_b->anchor = A_RIGHT | A_TOP;
	c->ed->anchor = A_ALL;
	// (Return in a field: on to the next, never Send by itself)
	c->to->on_enter = [c] { c->w->set_focus(c->cc); };
	c->cc->on_enter = [c] { c->w->set_focus(c->subj); };
	c->subj->on_enter = [c] { c->w->set_focus(c->ed); };
	c->send_b->on_click = [c] { compose_send(c); };
	c->w->on_close = [c] {
		if (c->sending) {
			alert("The message is being sent.");
			return false;
		}
		if ((!c->ed->text.empty() || !c->subj->value().empty()) && !getenv("NUGMAIL_TEST") &&
		    !ask("Close this message without sending it?", "Cancel", "Close"))
			return false;
		compose_close(c);
		return false;	// (closed already)
	};
	c->to->set(to);
	c->cc->set(cc);
	c->subj->set(subj);
	c->ed->set(body);
	c->w->set_focus(to.empty() ? (Widget *)c->to : (Widget *)c->ed);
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
		compose_open("", "", re(m.subject, "Fwd: "), b);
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
	  "Make an app password (Settings, Privacy & Security) "
	  "and use it here." },
	{ "Zoho Mail", "imap.zoho.com", "smtp.zoho.com", 993, 1, 465, 1,
	  "Turn IMAP on in Zoho's mail settings. In Europe the "
	  "servers are imap.zoho.eu and smtp.zoho.eu." },
	{ "GMX", "imap.gmx.com", "mail.gmx.com", 993, 1, 587, 2,
	  "Turn IMAP on in GMX's settings (POP3 & IMAP). For gmx.net "
	  "the servers are imap.gmx.net and mail.gmx.net." },
	{ "mail.com", "imap.mail.com", "smtp.mail.com", 993, 1, 587, 2,
	  "Turn IMAP on in mail.com's settings (POP3 & IMAP)." },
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

static void connect_all();

static void acct_open()
{
	int W = 470, H = 298, L = 118, R = W - 14, y = 12;	// (on the screen whole: 322 under the menu bar)
	Window *w = new Window(W, H, "Mail Account");
	w->modal = true;
	auto lab = [&](int x, int yy, int lw, const char *t) { new Label(w, x, yy, lw, 20, t, 1); };
	lab(8, y, L - 14, "Mail:");
	Popup *prov = new Popup(w, L, y, 160, 20);
	vector<string> names;
	for (int i = 0; i < NPROV; i++)
		names.push_back(PROVIDERS[i].name);
	prov->set_items(names, provider_index(acc.provider));
	y += 26;
	lab(8, y, L - 14, "Your name:");
	Field *fname = new Field(w, L, y, R - L, 20); y += 24;
	lab(8, y, L - 14, "Email address:");
	Field *femail = new Field(w, L, y, R - L, 20); y += 24;
	lab(8, y, L - 14, "Password:");
	Field *fpass = new Field(w, L, y, R - L, 20); y += 24;
	fpass->secret = true;
	lab(8, y, L - 14, "User name:");
	Field *fuser = new Field(w, L, y, R - L - 150, 20);
	new Label(w, R - 144, y, 144, 20, "(blank: the address)");
	y += 26;
	vector<string> secs = { "None", "TLS", "STARTTLS" };
	lab(8, y, L - 14, "IMAP server:");
	Field *fih = new Field(w, L, y, 150, 20);
	lab(L + 152, y, 40, "Port:");
	Field *fip = new Field(w, L + 196, y, 50, 20, 6);
	Popup *fis = new Popup(w, R - 96, y, 96, 20);
	fis->set_items(secs, acc.imap_sec);
	y += 24;
	lab(8, y, L - 14, "SMTP server:");
	Field *fsh = new Field(w, L, y, 150, 20);
	lab(L + 152, y, 40, "Port:");
	Field *fsp = new Field(w, L + 196, y, 50, 20, 6);
	Popup *fss = new Popup(w, R - 96, y, 96, 20);
	fss->set_items(secs, acc.smtp_sec);
	y += 28;
	Check *fv = new Check(w, L - 4, y, R - L, 20, "Check the servers' certificates", acc.verify);
	y += 26;
	Label *note[3];
	for (int k = 0; k < 3; k++)
		note[k] = new Label(w, 14, y + k * 14, W - 28, 14, "");
	Button *save = new Button(w, W - 14 - 74, H - 14 - 24, 74, 20, "Save", true);
	Button *cancel = new Button(w, save->r.x - 16 - 66, H - 14 - 24, 66, 20, "Cancel");
	w->cancel = cancel;

	auto note_set = [=](int p) {
		vector<string> ls = wrap_text(PROVIDERS[p].note, W - 28);
		for (int k = 0; k < 3; k++)
			note[k]->set(k < (int)ls.size() ? ls[k] : "");
	};
	auto preset = [=](int p) {
		if (p < 0 || p >= NPROV)
			p = NPROV - 1;
		const Provider &v = PROVIDERS[p];
		note_set(p);
		if (!*v.ihost)
			return;
		fih->set(v.ihost);
		fip->set(std::to_string(v.iport));
		fis->set(v.isec);
		fsh->set(v.shost);
		fsp->set(std::to_string(v.sport));
		fss->set(v.ssec);
		fv->set(true);
	};
	prov->on_change = [=] { preset(prov->value); };
	fname->set(acc.name);
	femail->set(acc.email);
	fpass->set(acc.pass);
	fuser->set(acc.user);
	fih->set(acc.imap_host);
	fip->set(std::to_string(acc.imap_port));
	fsh->set(acc.smtp_host);
	fsp->set(std::to_string(acc.smtp_port));
	if (acc.imap_host.empty())
		preset(provider_index(acc.provider));
	else
		note_set(provider_index(acc.provider));
	w->set_focus(acc.email.empty() ? fname : fpass);

	int result = -1;
	save->on_click = [&] {
		if (femail->value().find('@') == string::npos || trim(fih->value()).empty() ||
		    trim(fsh->value()).empty()) {
			alert("Fill in your email address and the servers.");
			return;
		}
		result = 1;
	};
	cancel->on_click = [&] { result = 0; };
	w->on_close = [&] { result = 0; return true; };
	App::get().run_until([&] { return result >= 0 || w->closed; });
	if (result == 1) {
		acc.provider = PROVIDERS[prov->value >= 0 ? prov->value : NPROV - 1].name;
		acc.name = fname->value();
		acc.email = trim(femail->value());
		acc.user = trim(fuser->value());
		acc.pass = fpass->value();
		acc.imap_host = trim(fih->value());
		acc.imap_port = atoi(fip->value().c_str());
		acc.imap_sec = fis->value < 0 ? 1 : fis->value;
		acc.smtp_host = trim(fsh->value());
		acc.smtp_port = atoi(fsp->value().c_str());
		acc.smtp_sec = fss->value < 0 ? 1 : fss->value;
		acc.verify = fv->on;
	}
	w->close();
	delete w;
	if (result == 1) {
		if (!prefs_save())
			alert("Couldn't save the settings in " + prefs_path() + ".");
		connect_all();
	}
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

static void save_attachment(unsigned uid, const string &id)
{
	std::map<unsigned, Shown>::iterator c = cache.find(uid);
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
	string path = dir + nm;
	if (!input("Save the attachment as:", path, "Save") || path.empty())
		return;
	string enc = p->enc, name = cur;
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
		alert("Dillo isn't here (/apps/Dillo).");
		return;
	}
	nug_launch(("/apps/Dillo\t" + url).c_str());
	status("Opening it in Dillo...");
}

static unsigned front_uid()
{
	App &a = App::get();
	for (size_t i = 0; i < msgwins.size(); i++)
		if (msgwins[i]->w == a.front)
			return msgwins[i]->uid;
	return shown_uid;
}

static void link_open(const string &u)
{
	if (!u.compare(0, 4, "att:"))
		save_attachment(front_uid(), u.substr(4));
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
	else
		status("Not opened: " + u);
}

static void open_in_dillo()
{
	unsigned uid = front_uid();
	std::map<unsigned, Shown>::iterator c = cache.find(uid);
	if (c == cache.end())
		return;
	char path[64];
	snprintf(path, sizeof path, "/tmp/nugmail-%u.html", uid);
	FILE *f = fopen(path, "w");
	if (!f)
		return;
	string h = c->second.orig.empty() ? text_to_html(c->second.text) : c->second.orig;
	fputs("<meta charset=\"utf-8\">\n", f);
	fwrite(h.data(), 1, h.size(), f);
	fclose(f);
	dillo_open(string("file://") + path);
}

// ---- folders made, renamed, deleted ----

static string folder_ask(const string &q, const string &def)
{
	string v = def;
	if (const char *t = getenv("NUGMAIL_NAME"))
		return t;
	if (!input(q, v))
		return "";
	return trim(v);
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
		alert("This folder can't be renamed.");
		return;
	}
	string n = folder_ask("The folder's new name:", f->show);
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
		alert("This folder can't be deleted.");
		return;
	}
	if (!ask("Delete the folder \"" + folder_show(*f) + "\" and every message in it?", "Cancel", "Delete"))
		return;
	string name = f->name;
	submit([] { imap.close(); }, NULL);
	folder_job([name] { return imap.remove(name); }, "Couldn't delete the folder", [] { folder_load("INBOX"); });
}

// Message > Move To...: the folders in a pop-up menu
static void move_ask()
{
	MsgInfo *m = selected_msg();
	if (!m)
		return;
	unsigned uid = m->uid;
	int W = 300, H = 106;
	Window *w = new Window(W, H, "Move To");
	w->modal = true;
	new Label(w, 16, 12, W - 32, 18, "Move the message to:");
	Popup *ch = new Popup(w, 16, 36, W - 32, 20);
	vector<string> names;
	vector<int> idx;
	for (size_t i = 0; i < folders.size(); i++)
		if (!folders[i].noselect && folders[i].name != cur) {
			names.push_back(folder_show(folders[i]));
			idx.push_back(i);
		}
	ch->set_items(names, 0);
	Button *ok = new Button(w, W - 16 - 74, H - 14 - 24, 74, 20, "Move", true);
	Button *no = new Button(w, ok->r.x - 16 - 66, H - 14 - 24, 66, 20, "Cancel");
	w->cancel = no;
	int result = -1;
	ok->on_click = [&] { result = 1; };
	no->on_click = [&] { result = 0; };
	w->on_close = [&] { result = 0; return true; };
	if (getenv("NUGMAIL_TEST"))
		App::get().after(3000, [&] { result = 0; });
	App::get().run_until([&] { return result >= 0 || w->closed; });
	int v = ch->value;
	w->close();
	delete w;
	if (result == 1 && v >= 0 && v < (int)idx.size())
		move_to(uid, folders[idx[v]].name, "move");
}

// ---- the window: its buttons, its menus ----

static int m_reply, m_replyall, m_fwd, m_archive, m_move, m_delete, m_unread, m_flag, m_dillo, m_send,
	m_window;

static void buttons_update()
{
	MsgInfo *m = selected_msg();
	b_reply->enable(m);
	b_replyall->enable(m);
	b_delete->enable(m);
	const Folder *ar = archive_folder();
	b_archive->enable(m && ar && ar->name != cur);
}

static Compose *front_compose()
{
	App &a = App::get();
	for (size_t i = 0; i < composes.size(); i++)
		if (composes[i]->w == a.front)
			return composes[i];
	return NULL;
}

static void menus_now()
{
	MsgInfo *m = selected_msg();
	App &a = App::get();
	int ids[] = { m_reply, m_replyall, m_fwd, m_move, m_delete, m_unread, m_flag, m_dillo, m_window };
	for (int id : ids)
		a.enable(id, m);
	const Folder *ar = archive_folder();
	a.enable(m_archive, m && ar && ar->name != cur);
	a.check(m_flag, m && m->flagged);
	a.enable(m_send, front_compose() != NULL);
	buttons_update();
}

static void list_picked()
{
	int v = list->cur;
	if (v < 0 || !list->picked(v))
		return;
	if (v == (int)msgs.size() && low_seq > 1) {
		list->sel.assign(list->sel.size(), 0);
		list->changed_row(v);
		list->cur = -1;
		older_load();
		return;
	}
	if (v < (int)msgs.size() && msgs[v].uid != shown_uid)
		message_show(msgs[v].uid);
	buttons_update();
}

// (a test's steps, NUGMAIL_TEST="show 1;reply;send;..." -- each when the
// worker's idle)
static vector<string> steps;
static void dump_paras(const vector<Para> &ps)
{
	for (size_t i = 0; i < ps.size(); i++) {
		const Para &p = ps[i];
		string l;
		if (p.rule)
			l = "----";
		for (size_t k = 0; k < p.spans.size(); k++) {
			const Span &s = p.spans[k];
			if (s.style & S_BOLD) l += "*";
			if (s.style & S_LINK) l += "[";
			l += s.text;
			if (s.style & S_LINK) l += "](" + s.link + ")";
			if (s.style & S_BOLD) l += "*";
		}
		fprintf(stderr, "  %s%*s%s\n", string(p.quote, '|').c_str(), p.indent / 4, "", l.c_str());
	}
}

static void step_next()
{
	if (pending || steps.empty()) {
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
	fprintf(stderr, "step: %s %s (status: %s)\n", st.c_str(), arg.c_str(), last_status.c_str());
	if (st == "show") {
		list->select(atoi(arg.c_str()) - 1);
		list_picked();
	} else if (st == "open") {
		MsgInfo *m = selected_msg();
		if (m)
			message_window(m->uid);
	} else if (st == "eml") {
		// (a one-part message from a file, put in the list as if fetched:
		// the window tried without a server)
		FILE *f = fopen(arg.c_str(), "rb");
		string all;
		char b[4096];
		size_t n;
		while (f && (n = fread(b, 1, sizeof b, f)) > 0)
			all.append(b, n);
		if (f)
			fclose(f);
		size_t he = all.find("\n\n");
		Headers h;
		h.parse(all.substr(0, he));
		string body = he == string::npos ? "" : all.substr(he + 2);
		MsgInfo m = MsgInfo();
		m.uid = 1000 + msgs.size();
		m.from = header_decode(h.get("from"));
		m.to = header_decode(h.get("to"));
		m.cc = header_decode(h.get("cc"));
		m.subject = header_decode(h.get("subject"));
		m.date = h.get("date");
		m.when = time(NULL);
		Shown s;
		head_line(s.paras, "From:", addrs_show(m.from));
		head_line(s.paras, "Date:", m.date);
		head_line(s.paras, "Subject:", m.subject);
		Para rule;
		rule.rule = true;
		rule.space = 2;
		s.paras.push_back(rule);
		size_t was = s.paras.size();
		if (lower(h.get("content-type")).find("html") != string::npos)
			html_paras(body, s.paras);
		else
			text_paras(body, s.paras);
		if (s.paras.size() > was)
			s.paras[was].space = 4;
		s.text = body;
		cache[m.uid] = s;
		msgs.insert(msgs.begin(), m);
		list_fill();
	} else if (st == "folder") folder_load(arg);
	else if (st == "reply") reply(false, false);
	else if (st == "replyall") reply(true, false);
	else if (st == "forward") reply(false, true);
	else if (st == "account") acct_open();
	else if (st == "moveask") move_ask();
	else if (st == "new") {
		compose_open("test@nugget.local", "", "Hello from NugMail \xc3\xa9", "Caf\xc3\xa9 body.\n.leading dot\n");
	} else if ((st == "typeed" || st == "typeto") && !composes.empty()) {
		// (keys typed into the last message's text or its To, each timed:
		// its handling and the drawing after)
		Compose *c = composes.back();
		Widget *w = st == "typeed" ? (Widget *)c->ed : (Widget *)c->to;
		c->w->set_focus(w);
		c->w->paint();
		long long a = now_ms();
		for (size_t i = 0; i < arg.size(); i++) {
			KeyEv k;
			k.key = K_CHAR;
			k.c = (unsigned char)arg[i];
			k.mods = 0;
			k.raw = &arg[i];
			k.n = 1;
			w->key(k);
			c->w->paint();
		}
		long long b = now_ms();
		fprintf(stderr, "typed %zu keys in %s: %.2f ms a key\n", arg.size(), st.c_str(),
			(double)(b - a) / (arg.size() ? arg.size() : 1));
	} else if (st == "send") {
		if (!composes.empty())
			compose_send(composes.back());
	} else if (st == "archive") archive_msg();
	else if (st == "delete") delete_msg();
	else if (st == "flag") { MsgInfo *m = selected_msg(); if (m) flag_set("\\Flagged", !m->flagged); }
	else if (st == "unread") { MsgInfo *m = selected_msg(); if (m) flag_set("\\Seen", !m->seen); }
	else if (st == "get") mail_get(false);
	else if (st == "move") {
		MsgInfo *m = selected_msg();
		if (m)
			move_to(m->uid, arg, "move");
	} else if (st == "mkfolder") {
		string nm = arg;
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
		if (c != cache.end()) {
			dump_paras(c->second.paras);
			fprintf(stderr, "---text---\n%s\n", c->second.text.c_str());
		}
		if (!composes.empty()) {
			Compose *k = composes.back();
			fprintf(stderr, "---compose to=%s cc=%s subj=%s---\n%s\n", k->to->value().c_str(),
				k->cc->value().c_str(), k->subj->value().c_str(), k->ed->text.c_str());
		}
	} else if (st == "quit")
		exit(0);
	App::get().after(2000, step_next);
}

int main()
{
	signal(SIGPIPE, SIG_IGN);
	srandom(time(NULL) ^ getpid());
	App &app = App::get();
	if (!app.init("NugMail"))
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
	nug_help("NugMail", HELP);

	// (smaller than the screen, the desktop centering it: 334 high with its
	// title and size box didn't fit the 322 under the menu bar)
	int W = 480, H = 256, bh = 20, x = 4;
	win = new Window(W, H, "NugMail", NUG_GROW);
	nug_min_size(win->id, 420, 200);
	win->on_close = [] {
		for (size_t i = 0; i < composes.size(); i++)
			if (composes[i]->sending) {
				alert("A message is still being sent.");
				return false;
			}
		exit(0);
		return true;
	};
	struct { const char *l; std::function<void()> f; Button **keep; } bs[] = {
		{ "Get Mail", [] { mail_get(false); }, NULL },
		{ "New", [] { compose_open("", "", "", ""); }, NULL },
		{ "Reply", [] { reply(false, false); }, &b_reply },
		{ "Reply All", [] { reply(true, false); }, &b_replyall },
		{ "Archive", archive_msg, &b_archive },
		{ "Delete", delete_msg, &b_delete },
	};
	for (auto &b : bs) {
		int bw = text_w(b.l) + 12;
		Button *k = new Button(win, x, 4, bw, bh, b.l);
		k->on_click = b.f;
		if (b.keep)
			*b.keep = k;
		x += bw + 4;
	}
	folder_ch = new Popup(win, x + 2, 4, W - x - 6, bh);
	folder_ch->anchor = A_LEFT | A_RIGHT | A_TOP;
	folder_ch->on_change = [] {
		int v = folder_ch->value;
		if (v >= 0 && v < (int)folder_items.size() && folders[folder_items[v]].name != cur)
			folder_load(folders[folder_items[v]].name);
	};

	int ty = bh + 8, lh = 90, sh = 18;
	list = new List(win, 0, ty, W, lh);
	list->cols = { { 14, -1 }, { 54, -1 }, { 132, -1 }, { 0, -1 } };
	list->count = [] { return (int)msgs.size() + (low_seq > 1 ? 1 : 0); };
	list->cell = list_cell;
	list->bold = [](int r) { return r < (int)msgs.size() && !msgs[r].seen; };
	list->on_select = list_picked;
	list->on_open = [](int r) {
		if (r < (int)msgs.size())
			message_window(msgs[r].uid);
		else
			list_picked();
	};
	list->on_key = [](const KeyEv &k) {
		if (k.key == K_DELETE || k.key == K_BACKSPACE) {
			delete_msg();
			return true;
		}
		if (k.key == K_CHAR && k.c == ' ')
			return view->key(k);
		return false;
	};
	list->anchor = A_LEFT | A_RIGHT | A_TOP;
	view = new TextView(win, 0, ty + lh + 2, W, H - ty - lh - 2 - sh);
	view->anchor = A_ALL;
	view->on_link = link_open;
	statusbar = new Label(win, 4, H - sh, W - 8, sh, "");
	statusbar->anchor = A_LEFT | A_RIGHT | A_BOTTOM;

	int mf = NUG_FILE;
	app.item(mf, "New Message", 'N', [] { compose_open("", "", "", ""); });
	m_send = app.item(mf, "Send Message", 'D', [] { Compose *k = front_compose(); if (k) compose_send(k); });
	app.item(mf, "Get Mail", 'G', [] { mail_get(false); });
	app.item(mf, "-", 0, NULL);
	app.item(mf, "Account Settings...", 0, acct_open);
	app.item(mf, "-", 0, NULL);
	int mm = app.menu("Message");
	m_window = app.item(mm, "Open in a Window", 'O', [] { MsgInfo *m = selected_msg(); if (m) message_window(m->uid); });
	m_dillo = app.item(mm, "Open in Dillo", 0, open_in_dillo);
	app.item(mm, "-", 0, NULL);
	m_reply = app.item(mm, "Reply", 'R', [] { reply(false, false); });
	m_replyall = app.item(mm, "Reply All", 0, [] { reply(true, false); });
	m_fwd = app.item(mm, "Forward", 0, [] { reply(false, true); });
	app.item(mm, "-", 0, NULL);
	m_archive = app.item(mm, "Archive", 0, archive_msg);
	m_move = app.item(mm, "Move To...", 0, move_ask);
	m_delete = app.item(mm, "Delete", 0, delete_msg);
	app.item(mm, "-", 0, NULL);
	m_unread = app.item(mm, "Mark as Unread", 'U', [] { MsgInfo *m = selected_msg(); if (m) flag_set("\\Seen", !m->seen); });
	m_flag = app.item(mm, "Flag", 'L', [] { MsgInfo *m = selected_msg(); if (m) flag_set("\\Flagged", !m->flagged); });
	int mb = app.menu("Mailbox");
	app.item(mb, "New Folder...", 0, folder_new);
	app.item(mb, "Rename Folder...", 0, folder_rename);
	app.item(mb, "Delete Folder...", 0, folder_delete);
	app.on_menus = menus_now;
	app.on_quit = [] {
		for (size_t i = 0; i < composes.size(); i++)
			if (composes[i]->sending) {
				alert("A message is still being sent.");
				return;
			}
		exit(0);
	};
	list->take_focus();
	buttons_update();

	prefs_load();
	if (acc.email.empty() || acc.imap_host.empty()) {
		vector<Para> ps(2);
		ps[0].spans.push_back(Span{ "Welcome to NugMail", S_BOLD, "" });
		ps[1].space = 6;
		ps[1].spans.push_back(Span{ "Set up your mail account (File > Account Settings...): Gmail, iCloud, "
					    "Yahoo, AOL, Fastmail, Zoho, GMX, mail.com, or any IMAP server.", 0, "" });
		view->set(ps);
		if (!getenv("NUGMAIL_TEST"))
			app.after(300, acct_open);
	} else
		connect_all();
	app.after(300000, check_timer);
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
		app.after(3000, step_next);
	}
	app.run();
	return 0;
}
