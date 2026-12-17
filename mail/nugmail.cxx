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
	"File > Preferences... sets up your mail, the layout and your signature.\n"
	"Pick a folder at the top. Click a message to read it; double-click it (or\n"
	"Return) for a window of its own. Drag the line between the list and it.\n"
	"Search: type to narrow the list; Return searches the whole folder.\n"
	"Mailbox: show all, unread or flagged messages; sort by date, sender, subject.\n"
	"Save as Draft (Command-S) keeps a message in Drafts; open it there to go on.";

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

// the window's panes: the list of messages above the one shown (0) or beside
// it (1), and how tall (wide, beside) the list's made -- kept with the account
static int layout_side = 1, split_h = 90, split_w = 200;	// (beside: the default)
static int sort_by;			// the list: 0 by date (newest first), 1 sender, 2 subject

// Preferences' others: the signature, and how mail's checked and quoted
struct Settings {
	string sig;			// (without its "-- " line: added as it's put in)
	bool sig_new = true, sig_reply = true, sig_above = true, quote = true;
	int check_min = 5;		// (0: only with Get Mail)
	bool beep = true, mark_read = true;
};
static Settings set_;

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
		else if (k == "layout") layout_side = v == "beside";
		else if (k == "sort") sort_by = atoi(v.c_str()) % 3;
		else if (k == "signature") set_.sig = b64_decode(v);
		else if (k == "sig_new") set_.sig_new = atoi(v.c_str()) != 0;
		else if (k == "sig_reply") set_.sig_reply = atoi(v.c_str()) != 0;
		else if (k == "sig_above") set_.sig_above = atoi(v.c_str()) != 0;
		else if (k == "quote") set_.quote = atoi(v.c_str()) != 0;
		else if (k == "check_min") set_.check_min = atoi(v.c_str());
		else if (k == "beep") set_.beep = atoi(v.c_str()) != 0;
		else if (k == "mark_read") set_.mark_read = atoi(v.c_str()) != 0;
		else if (k == "split_h") split_h = atoi(v.c_str());
		else if (k == "split_w") split_w = atoi(v.c_str());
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
	fprintf(f, "layout=%s\nsplit_h=%d\nsplit_w=%d\nsort=%d\n", layout_side ? "beside" : "above", split_h,
		split_w, sort_by);
	fprintf(f, "signature=%s\nsig_new=%d\nsig_reply=%d\nsig_above=%d\nquote=%d\ncheck_min=%d\nbeep=%d\n"
		   "mark_read=%d\n", b64_encode(set_.sig).c_str(), set_.sig_new, set_.sig_reply, set_.sig_above,
		set_.quote, set_.check_min, set_.beep, set_.mark_read);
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
static Button *b_reply, *b_archive, *b_delete;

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

// ---- what the list shows: msgs sorted and picked out (vis: its rows,
// msgs' indices) -- by date, sender or subject; all, unread or flagged
// ones; those with the words looked for (in who, to whom, the subject, or
// the server's search of their text) ----

static vector<int> vis;
static int show_only;			// 0 all, 1 unread, 2 flagged
static string find_text;		// (lowered; "" none)
static vector<unsigned> found;		// (the server's search for find_text: UIDs)
static Field *search_f;			// (the toolbar's: Search)
static int find_t;			// (its timer: the list a moment after a key)

static MsgInfo *msg_at(int row)
{
	return row >= 0 && row < (int)vis.size() ? &msgs[vis[row]] : NULL;
}

static int row_of_index(int i)
{
	for (size_t r = 0; r < vis.size(); r++)
		if (vis[r] == i)
			return (int)r;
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
	return list->picked(list->cur) ? msg_at(list->cur) : NULL;
}

// ---- the list of messages ----

static string list_cell(int r, int c)
{
	if (r >= (int)vis.size())
		return c == 3 ? "(older messages: click to get them)" : "";
	const MsgInfo &m = msgs[vis[r]];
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

static string who_of(const MsgInfo &m)
{
	vector<Addr> a = parse_addrs(is_sent_like() ? m.to : m.from);
	return a.empty() ? "" : lower(addr_show(a[0]));
}

// a subject as it's sorted: "Re:", "Fwd:" and the like off its front
static string subject_key(const string &s)
{
	string l = lower(s);
	for (bool again = true; again;) {
		again = false;
		size_t i = 0;
		while (i < l.size() && l[i] == ' ')
			i++;
		static const char *pre[] = { "re:", "fwd:", "fw:", "aw:", "sv:", 0 };
		for (int k = 0; pre[k]; k++)
			if (!l.compare(i, strlen(pre[k]), pre[k])) {
				l = l.substr(i + strlen(pre[k]));
				again = true;
			}
	}
	size_t i = 0;
	while (i < l.size() && l[i] == ' ')
		i++;
	return l.substr(i);
}

static bool msg_shown(const MsgInfo &m)
{
	if (show_only == 1 && m.seen)
		return false;
	if (show_only == 2 && !m.flagged)
		return false;
	if (find_text.empty())
		return true;
	if (std::find(found.begin(), found.end(), m.uid) != found.end())
		return true;
	return lower(m.subject).find(find_text) != string::npos ||
	       lower(header_decode(m.from)).find(find_text) != string::npos ||
	       lower(header_decode(m.to)).find(find_text) != string::npos;
}

static void vis_make()
{
	vis.clear();
	for (size_t i = 0; i < msgs.size(); i++)
		if (msg_shown(msgs[i]))
			vis.push_back((int)i);
	if (sort_by == 1 || sort_by == 2) {
		vector<string> key(msgs.size());
		for (size_t k = 0; k < vis.size(); k++)
			key[vis[k]] = sort_by == 1 ? who_of(msgs[vis[k]]) : subject_key(msgs[vis[k]].subject);
		// (the same: newest first, as msgs is)
		std::stable_sort(vis.begin(), vis.end(), [&key](int a, int b) { return key[a] < key[b]; });
	}
}

static void list_fill()
{
	vis_make();
	list->sel.clear();
	list->cur = -1;
	list->changed();
	int k = row_of_index(msg_index(shown_uid));
	if (k >= 0)
		list->select(k);
}

// msgs[i] changed: its row drawn again (if it's shown)
static void list_row(int i)
{
	int r = row_of_index(i);
	if (r >= 0)
		list->changed_row(r);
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
	find_text.clear();		// (a new folder: everything in it)
	found.clear();
	if (search_f)
		search_f->set("");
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
				if (n && quiet && set_.beep)
					nug_beep();
			}
		}
		delete out;
		delete err;
	});
}

// every check_min minutes (Preferences' Layout): new mail looked for
static int check_t;
static void check_timer()
{
	check_t = 0;
	if (set_.check_min <= 0)
		return;
	if (!pending && !cur.empty() && !acc.email.empty())
		mail_get(true);
	check_t = App::get().after(set_.check_min * 60000, check_timer);
}

static void check_again()	// (the interval changed: from now)
{
	if (check_t)
		App::get().cancel(check_t);
	check_t = set_.check_min > 0 ? App::get().after(set_.check_min * 60000, check_timer) : 0;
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
	bool mark = !m.seen && set_.mark_read;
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
				// (the SE/30's room: 150 kept, the oldest -- lowest UIDs --
				// let go first; all of them went at 40 before, the Plus's
				// size, and going back up the list fetched them again)
				while (cache.size() >= 150 && cache.begin()->first != shown_uid)
					cache.erase(cache.begin());
				cache[uid] = *s;
				int k = msg_index(uid);
				if (k >= 0 && !msgs[k].seen && set_.mark_read) {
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
			if (row_of_index(k) >= 0)
				list->select(row_of_index(k));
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
	int row = row_of_index(i);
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
	if (!vis.empty() && row >= 0) {
		int k = row < (int)vis.size() ? row : (int)vis.size() - 1;
		list->select(k);
		message_show(msg_at(k)->uid);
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
	// its draft: in the Drafts folder (draft_folder), by its Message-ID
	// (the same each time it's saved: the copy before taken away), and a
	// draft opened that had none, by its UID
	string draft_mid, draft_folder;
	unsigned draft_uid;
	bool saving;
	string saved;		// (what it was when last saved, or opened: compose_state's)
	// files sent with it: where each is, its name, its size
	struct Att { string path, name; long long size; };
	vector<Att> atts;
	Popup *att_p;		// ("2 attached": each, picked, asked to take it off)
};
static vector<Compose *> composes;

static void compose_close(Compose *c)
{
	// (attachments copied out to /tmp for it -- a draft's, a forward's: away)
	for (size_t i = 0; i < c->atts.size(); i++) {
		const string &p = c->atts[i].path;
		if (!p.compare(0, 13, "/tmp/nugmail-")) {
			unlink(p.c_str());
			rmdir(p.substr(0, p.rfind('/')).c_str());
		}
	}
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

// the message as it goes: its headers (From, To, Cc, the Subject; Message-ID
// mid) and its text
// a file's type, as its name says (what a mail program shows it as)
static string mime_type(const string &name)
{
	static const char *t[][2] = {
		{ "txt", "text/plain" }, { "c", "text/plain" }, { "h", "text/plain" }, { "md", "text/plain" },
		{ "sh", "text/plain" }, { "lua", "text/plain" }, { "vlu", "text/plain" }, { "csv", "text/csv" },
		{ "html", "text/html" }, { "htm", "text/html" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" },
		{ "png", "image/png" }, { "gif", "image/gif" }, { "bmp", "image/bmp" }, { "pdf", "application/pdf" },
		{ "zip", "application/zip" }, { "gz", "application/gzip" }, { "tar", "application/x-tar" },
		{ "wav", "audio/wav" }, { "mp3", "audio/mpeg" }, { "eml", "message/rfc822" }, { 0, 0 } };
	size_t d = name.rfind('.');
	string e = d == string::npos ? "" : lower(name.substr(d + 1));
	for (int k = 0; t[k][0]; k++)
		if (e == t[k][0])
			return t[k][1];
	return "application/octet-stream";
}

// a parameter's value, quoted (a name not in ASCII: RFC 2047's, as mail does)
static string qparam(const string &v)
{
	string e = header_encode(v), r = "\"";
	for (size_t i = 0; i < e.size(); i++) {
		if (e[i] == '"' || e[i] == '\\')
			r += '\\';
		r += e[i];
	}
	return r + "\"";
}

// the message as it goes: its headers (From, To, Cc, the Subject; Message-ID
// mid), its text, and its attachments (multipart/mixed, each in base64)
static bool compose_build(Compose *c, const string &mid, string &m, string &err)
{
	string body = c->ed->text;
	string from = acc.name.empty() ? acc.email
		     : header_encode(acc.name) == acc.name ? "\"" + acc.name + "\" <" + acc.email + ">"
							       : header_encode(acc.name) + " <" + acc.email + ">";
	m = "Date: " + rfc_date(time(NULL)) + "\r\nFrom: " + from + "\r\n";
	if (!c->to->value().empty())
		m += "To: " + c->to->value() + "\r\n";
	if (!c->cc->value().empty())
		m += "Cc: " + c->cc->value() + "\r\n";
	m += "Subject: " + header_encode(c->subj->value()) + "\r\n";
	m += "Message-ID: " + mid + "\r\n";
	if (!c->inreplyto.empty())
		m += "In-Reply-To: " + c->inreplyto + "\r\nReferences: " +
		     (c->refs.empty() ? "" : c->refs + "\r\n ") + c->inreplyto + "\r\n";
	m += "MIME-Version: 1.0\r\nUser-Agent: NugMail/" VERSION " (Nugget Linux)\r\n";
	string bound;
	if (!c->atts.empty()) {
		char b[64];
		snprintf(b, sizeof b, "=_NugMail_%lx_%x", (long)time(NULL), (unsigned)random());
		bound = b;
		m += "Content-Type: multipart/mixed; boundary=\"" + bound + "\"\r\n\r\n"
		     "This is a message in parts (MIME).\r\n\r\n--" + bound + "\r\n";
	}
	m += "Content-Type: text/plain; charset=utf-8\r\n";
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
	for (size_t i = 0; i < c->atts.size(); i++) {
		const Compose::Att &a = c->atts[i];
		FILE *f = fopen(a.path.c_str(), "rb");
		if (!f) {
			err = "Couldn't read the attachment " + a.path + ".";
			return false;
		}
		string data;
		char buf[8192];
		size_t n;
		while ((n = fread(buf, 1, sizeof buf, f)) > 0)
			data.append(buf, n);
		fclose(f);
		string t = mime_type(a.name), e = b64_encode(data);
		data.clear();
		m += "--" + bound + "\r\nContent-Type: " + t + "; name=" + qparam(a.name) +
		     "\r\nContent-Disposition: attachment; filename=" + qparam(a.name) +
		     "\r\nContent-Transfer-Encoding: base64\r\n\r\n";
		m.reserve(m.size() + e.size() + e.size() / 76 * 2 + 4);
		for (size_t k = 0; k < e.size(); k += 76)
			m += e.substr(k, 76) + "\r\n";
	}
	if (!c->atts.empty())
		m += "--" + bound + "--\r\n";
	return true;
}

// ---- drafts: a message being written, kept in the Drafts folder ----

static string compose_state(Compose *c)
{
	string s = c->to->value() + "\n" + c->cc->value() + "\n" + c->subj->value() + "\n" + c->ed->text;
	for (size_t i = 0; i < c->atts.size(); i++)
		s += "\n\x01" + c->atts[i].path;
	return s;
}

// (the worker's) a draft's older copies taken away from folder dname: those
// with Message-ID mid, and old_uid (one opened that had none) -- not keep
static void draft_drop(const string &dname, const string &mid, unsigned old_uid, unsigned keep,
		       vector<unsigned> &gone)
{
	vector<unsigned> u;
	if (!mid.empty())
		with(dname, [&] { return imap.search_msgid(mid, u); });
	if (old_uid && std::find(u.begin(), u.end(), old_uid) == u.end())
		u.push_back(old_uid);
	for (size_t i = 0; i < u.size(); i++)
		if (u[i] != keep && with(dname, [&] { return imap.store(u[i], true, "\\Deleted") &&
								imap.expunge_uid(u[i]); }))
			gone.push_back(u[i]);
}

// (here, after) the drafts gone, out of the list if it's the Drafts folder's
static void drafts_gone(const string &dname, const vector<unsigned> &gone)
{
	if (dname != cur)
		return;
	for (size_t i = 0; i < gone.size(); i++)
		if (msg_index(gone[i]) >= 0)
			msg_remove_shown(gone[i]);
}

static Compose *compose_open(const string &to, const string &cc, const string &subj, const string &body);

// saved in the Drafts folder (made, "Drafts", if there's none), the copy
// before taken away; then(), once it's saved
static void draft_save(Compose *c, std::function<void()> then = nullptr)
{
	if (c->sending || c->saving)
		return;
	const Folder *df = folder_by_special("\\Drafts");
	string dname = df ? df->name : "Drafts";
	bool make = !df;
	if (c->draft_mid.empty())
		c->draft_mid = message_id();
	string m, berr, mid = c->draft_mid, state = compose_state(c);
	if (!compose_build(c, mid, m, berr)) {
		alert(berr);
		return;
	}
	unsigned old_uid = c->draft_folder == dname ? c->draft_uid : 0;
	c->saving = true;
	status("Saving the draft...");
	string *err = new string;
	vector<unsigned> *gone = new vector<unsigned>;
	unsigned *nu = new unsigned(0);
	submit([dname, make, m, mid, old_uid, err, gone, nu] {
		wstatus("Saving the draft...");
		if (make)
			with("", [&] { imap.create(dname); return true; });	// (there already: no matter)
		if (!with("", [&] { return imap.append(dname, "\\Draft \\Seen", m); })) {
			*err = imap.err;
			return;
		}
		*nu = imap.appended;
		if (!*nu) {		// (no UIDPLUS: the newest with its Message-ID is it)
			vector<unsigned> u;
			if (with(dname, [&] { return imap.search_msgid(mid, u); }) && !u.empty())
				*nu = *std::max_element(u.begin(), u.end());
		}
		if (*nu)
			draft_drop(dname, mid, old_uid, *nu, *gone);
	}, [c, dname, make, state, err, gone, nu, then] {
		c->saving = false;
		if (!err->empty())
			say_failed("Couldn't save the draft", *err);
		else {
			c->saved = state;
			c->draft_folder = dname;
			c->draft_uid = *nu;
			status("Draft saved.");
			drafts_gone(dname, *gone);
			if (make)
				folders_load(nullptr);
			else if (dname == cur)
				mail_get(true);		// (the new copy, in the list)
			if (then)
				then();
		}
		delete err;
		delete gone;
		delete nu;
	});
}

// (the worker's) a message's attachments copied out, each to a file in a
// folder of its own in /tmp -- a draft opened again, or a forward: theirs
// attached again (taken away as its window closes: compose_close)
static bool atts_fetch(const string &folder, unsigned uid, const vector<Part> &parts,
		       vector<Compose::Att> &out, string &err)
{
	if (parts.empty())
		return true;
	char d[80];
	snprintf(d, sizeof d, "/tmp/nugmail-%u-%lx-%x", uid, (long)time(NULL), (unsigned)random());
	mkdir(d, 0700);
	for (size_t i = 0; i < parts.size(); i++) {
		const Part &p = parts[i];
		string raw;
		if (!with(folder, [&] { return imap.body_part(uid, p.id, raw); })) {
			err = imap.err;
			return false;
		}
		string data = cte_decode(raw, p.enc);
		raw.clear();
		string nm = p.name.empty() ? "attachment-" + std::to_string(i + 1) : p.name;
		for (size_t k = 0; k < nm.size(); k++)
			if (nm[k] == '/')
				nm[k] = '-';
		string path = string(d) + "/" + nm;
		FILE *f = fopen(path.c_str(), "wb");
		bool ok = f && fwrite(data.data(), 1, data.size(), f) == data.size();
		if (f && fclose(f) != 0)
			ok = false;
		if (!ok) {
			err = "Couldn't keep " + nm + " in /tmp (the RAM short?).";
			return false;
		}
		out.push_back(Compose::Att{ path, nm, (long long)data.size() });
	}
	return true;
}

static void atts_show(Compose *c);

// a draft opened to go on with: in a message window, as it was
static void draft_open(unsigned uid)
{
	int k = msg_index(uid);
	if (k < 0)
		return;
	for (size_t i = 0; i < composes.size(); i++)
		if (composes[i]->draft_uid == uid && composes[i]->draft_folder == cur)
			return;		// (open already)
	MsgInfo m = msgs[k];
	string folder = cur;
	auto open = [m, folder, uid](string text, const vector<Compose::Att> &atts) {
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
			text.pop_back();
		Compose *c = compose_open(addrs_show(m.to), addrs_show(m.cc), m.subject, text);
		c->draft_uid = uid;
		c->draft_folder = folder;
		c->draft_mid = m.msgid;
		c->inreplyto = m.inreplyto;
		c->refs = m.refs;
		c->atts = atts;
		atts_show(c);
		c->saved = compose_state(c);
		c->w->set_focus(c->ed);
	};
	std::map<unsigned, Shown>::iterator ci = cache.find(uid);
	if (ci != cache.end() && ci->second.atts.empty()) {
		open(ci->second.text, vector<Compose::Att>());
		return;
	}
	status("Opening the draft...");
	bool have = ci != cache.end();
	Shown *sh = new Shown;
	if (have)
		*sh = ci->second;
	string *err = new string;
	vector<Compose::Att> *av = new vector<Compose::Att>;
	submit([folder, uid, m, sh, err, have, av] {
		if (!have && !with(folder, [&] { *sh = Shown(); return message_fetch(uid, m, *sh); })) {
			*err = imap.err;
			return;
		}
		atts_fetch(folder, uid, sh->atts, *av, *err);	// (its attachments, again)
	}, [sh, err, open, av] {
		if (!err->empty())
			say_failed("Couldn't open the draft", *err);
		else {
			status("");
			open(sh->text, *av);
		}
		delete sh;
		delete err;
		delete av;
	});
}

static bool in_drafts()
{
	const Folder *f = folder_named(cur);
	return f && f == folder_by_special("\\Drafts");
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
	string m, berr;
	if (!compose_build(c, message_id(), m, berr)) {
		alert(berr);
		return;
	}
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
	string dname = c->draft_folder, dmid = c->draft_mid;
	unsigned duid = c->draft_uid;
	vector<unsigned> *gone = new vector<unsigned>;
	submit([a, rcpts, m, sent_name, ruid, rfolder, err, dname, dmid, duid, gone] {
		wstatus("Sending to " + a.smtp_host + "...");
		if (!smtp_send(a.smtp_host, a.smtp_port, a.smtp_sec, a.verify, a.user.empty() ? a.email : a.user,
			       a.login_pass(), a.email, rcpts, m, *err))
			return;
		if (!sent_name.empty())
			with("", [&] { return imap.append(sent_name, "\\Seen", m); });
		if (ruid && !rfolder.empty())
			with(rfolder, [&] { return imap.store(ruid, true, "\\Answered"); });
		if (!dname.empty())	// (sent: its draft's done with)
			draft_drop(dname, dmid, duid, 0, *gone);
	}, [c, err, ruid, rfolder, dname, gone] {
		if (!err->empty()) {
			c->sending = false;
			c->send_b->enable(true);
			c->w->title("New Message");
			say_failed("Couldn't send the message", *err);
		} else {
			status("Sent.");
			compose_close(c);
			drafts_gone(dname, *gone);
			if (rfolder == cur) {
				int k = msg_index(ruid);
				if (k >= 0) {
					msgs[k].answered = true;
					list_row(k);
				}
			}
		}
		delete err;
		delete gone;
	});
}

static string size_show(unsigned n);

// the pop-up: "None attached", or "2 attached (1.2 MB)" and each, to take off
static void atts_show(Compose *c)
{
	vector<string> items;
	long long tot = 0;
	for (size_t i = 0; i < c->atts.size(); i++)
		tot += c->atts[i].size;
	if (c->atts.empty())
		items.push_back("No attachments");
	else
		items.push_back(std::to_string(c->atts.size()) + (c->atts.size() == 1 ? " attachment (" : " attachments (") +
				size_show(tot) + ")");
	for (size_t i = 0; i < c->atts.size(); i++)
		items.push_back(c->atts[i].name + " (" + size_show(c->atts[i].size) + ")");
	c->att_p->set_items(items, 0);
	c->att_p->enable(!c->atts.empty());
}

// a file attached: picked from the disks
static void compose_attach(Compose *c)
{
	static string last;		// (the folder last picked from)
	string path = last;
	if (!choose_file("Attach a file to this message:", path, "Attach"))
		return;
	last = path;
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return;
	long long tot = st.st_size;
	for (size_t i = 0; i < c->atts.size(); i++)
		tot += c->atts[i].size;
	// (as it goes: base64, a third bigger; most servers take 25 MB at most)
	if (tot * 4 / 3 > 25LL * 1024 * 1024 &&
	    !ask("That's " + size_show(tot) + " attached: more than most mail servers take (25 MB, "
		 "a third more as it's sent). Attach it anyway?", "Cancel", "Attach"))
		return;
	c->atts.push_back(Compose::Att{ path, path.substr(path.rfind('/') + 1), (long long)st.st_size });
	atts_show(c);
}

static Compose *compose_open(const string &to, const string &cc, const string &subj, const string &body)
{
	Compose *c = new Compose;
	c->reply_uid = 0;
	c->sending = false;
	c->draft_uid = 0;
	c->saving = false;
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
	// (its attachments: Attach..., and what's attached -- one picked, taken off)
	Button *attach = new Button(c->w, L, 78, Button::width_for("Attach..."), 20, "Attach...");
	c->att_p = new Popup(c->w, attach->r.x1() + 8, 78, W - attach->r.x1() - 16, 20);
	c->att_p->every = true;
	c->att_p->anchor = A_LEFT | A_RIGHT | A_TOP;
	c->ed = new TextEdit(c->w, 0, 104, W, H - 104);
	attach->on_click = [c] { compose_attach(c); };
	c->att_p->on_change = [c] {
		int k = c->att_p->value - 1;	// (the first item: how many)
		if (k >= 0 && k < (int)c->atts.size() &&
		    ask("Take \"" + c->atts[k].name + "\" off this message?", "Cancel", "Take Off"))
			c->atts.erase(c->atts.begin() + k);
		atts_show(c);
	};
	c->to->anchor = c->cc->anchor = c->subj->anchor = A_LEFT | A_RIGHT | A_TOP;
	c->send_b->anchor = A_RIGHT | A_TOP;
	c->ed->anchor = A_ALL;
	// (Return in a field: on to the next, never Send by itself)
	c->to->on_enter = [c] { c->w->set_focus(c->cc); };
	c->cc->on_enter = [c] { c->w->set_focus(c->subj); };
	c->subj->on_enter = [c] { c->w->set_focus(c->ed); };
	c->send_b->on_click = [c] { compose_send(c); };
	c->w->on_close = [c] {
		if (c->sending || c->saving) {
			alert(c->sending ? "The message is being sent." : "The draft is being saved.");
			return false;
		}
		// (changed since it was opened or saved: kept as a draft, or not)
		string now = compose_state(c);
		if (now != c->saved && (!c->ed->text.empty() || !c->subj->value().empty() ||
					!c->to->value().empty()) && !getenv("NUGMAIL_TEST")) {
			int k = choose("Save this message as a draft before closing it?", "Don't Save", "Cancel",
				       "Save");
			if (k == 0)
				return false;
			if (k == 1) {
				draft_save(c, [c] { compose_close(c); });
				return false;
			}
		}
		compose_close(c);
		return false;	// (closed already)
	};
	c->to->set(to);
	c->cc->set(cc);
	c->subj->set(subj);
	c->ed->set(body);
	atts_show(c);
	c->saved = compose_state(c);
	c->w->set_focus(to.empty() ? (Widget *)c->to : (Widget *)c->ed);
	composes.push_back(c);
	return c;
}

// the signature, as it's put in a message ("-- " above it, as mail's had
// it), or nothing: kind 0 a new message's, 1 a reply's or a forward's
static string sig_text(int kind)
{
	if (set_.sig.empty() || !(kind ? set_.sig_reply : set_.sig_new))
		return "";
	return "\n\n-- \n" + set_.sig + "\n";
}

// a reply's (a forward's) text: the signature above what's quoted or under
static string with_sig(const string &quoted_text)
{
	string sg = sig_text(1);
	if (sg.empty())
		return quoted_text;
	if (set_.sig_above || quoted_text.empty())
		return sg + quoted_text;
	return quoted_text + sg.substr(1);
}

static Compose *compose_new(const string &to = "", const string &subj = "")
{
	return compose_open(to, "", subj, sig_text(0));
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
		string subj = re(m.subject, "Fwd: ");
		if (c == cache.end() || c->second.atts.empty()) {
			compose_open("", "", subj, with_sig(b));
			return;
		}
		// (its attachments forwarded too: fetched, attached)
		vector<Part> parts = c->second.atts;
		string folder = cur;
		unsigned uid = m.uid;
		vector<Compose::Att> *av = new vector<Compose::Att>;
		string *err = new string;
		status("Getting the attachments to forward...");
		submit([folder, uid, parts, av, err] {
			atts_fetch(folder, uid, parts, *av, *err);
		}, [b, subj, av, err] {
			if (!err->empty())
				say_failed("Couldn't get the attachments to forward", *err);
			status("");
			Compose *k = compose_open("", "", subj, with_sig(b));
			k->atts = *av;
			atts_show(k);
			k->saved = compose_state(k);
			delete av;
			delete err;
		});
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
	Compose *k = compose_open(tos, ccs, re(m.subject, "Re: "), with_sig(set_.quote ? quoted(text, m) : ""));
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

static void layout_set(int side);

// Preferences: three tabs -- Account (the servers), Layout (the panes, how
// often mail's looked for), Personalization (your name, the signature, how
// replies are made). tab: the one shown first.
static void prefs_open(int tab)
{
	int W = 470, H = 300, L = 118, R = W - 22, y0 = 40;	// (on the screen whole: under the menu bar)
	Window *w = new Window(W, H, "NugMail Preferences");
	w->modal = true;
	Tabs *tabs = new Tabs(w, 8, 8, W - 16, H - 8 - 42, { "Account", "Layout", "Personalization" });
	auto lab = [&](int pg, int x, int yy, int lw, const char *t) {
		tabs->add(pg, new Label(w, x, yy, lw, 20, t, 1));
	};
	// ---- Account ----
	int y = y0;
	lab(0, 14, y, L - 20, "Mail:");
	Popup *prov = new Popup(w, L, y, 160, 20);
	tabs->add(0, prov);
	vector<string> names;
	for (int i = 0; i < NPROV; i++)
		names.push_back(PROVIDERS[i].name);
	prov->set_items(names, provider_index(acc.provider));
	y += 25;
	lab(0, 14, y, L - 20, "Email address:");
	Field *femail = new Field(w, L, y, R - L, 20); tabs->add(0, femail); y += 23;
	lab(0, 14, y, L - 20, "Password:");
	Field *fpass = new Field(w, L, y, R - L, 20); tabs->add(0, fpass); y += 23;
	fpass->secret = true;
	lab(0, 14, y, L - 20, "User name:");
	Field *fuser = new Field(w, L, y, R - L - 150, 20); tabs->add(0, fuser);
	tabs->add(0, new Label(w, R - 144, y, 144, 20, "(blank: the address)"));
	y += 25;
	vector<string> secs = { "None", "TLS", "STARTTLS" };
	lab(0, 14, y, L - 20, "IMAP server:");
	Field *fih = new Field(w, L, y, 150, 20); tabs->add(0, fih);
	lab(0, L + 152, y, 40, "Port:");
	Field *fip = new Field(w, L + 196, y, 50, 20, 6); tabs->add(0, fip);
	Popup *fis = new Popup(w, R - 96, y, 96, 20); tabs->add(0, fis);
	fis->set_items(secs, acc.imap_sec);
	y += 23;
	lab(0, 14, y, L - 20, "SMTP server:");
	Field *fsh = new Field(w, L, y, 150, 20); tabs->add(0, fsh);
	lab(0, L + 152, y, 40, "Port:");
	Field *fsp = new Field(w, L + 196, y, 50, 20, 6); tabs->add(0, fsp);
	Popup *fss = new Popup(w, R - 96, y, 96, 20); tabs->add(0, fss);
	fss->set_items(secs, acc.smtp_sec);
	y += 26;
	Check *fv = new Check(w, L - 4, y, R - L, 20, "Check the servers' certificates", acc.verify);
	tabs->add(0, fv);
	y += 24;
	Label *note[3];
	for (int k = 0; k < 3; k++)
		tabs->add(0, note[k] = new Label(w, 20, y + k * 14, W - 40, 14, ""));

	// ---- Layout ----
	y = y0;
	lab(1, 14, y, L + 26 - 14 - 6, "Message list:");
	Popup *flay = new Popup(w, L + 26, y, 190, 20); tabs->add(1, flay);
	flay->set_items({ "Above the message", "Beside the message" }, layout_side);
	y += 28;
	lab(1, 14, y, L + 26 - 14 - 6, "Check for mail:");
	Popup *fchk = new Popup(w, L + 26, y, 190, 20); tabs->add(1, fchk);
	static const int mins[] = { 1, 5, 15, 30, 60, 0 };
	int ci = 1;
	for (int k = 0; k < 6; k++)
		if (mins[k] == set_.check_min)
			ci = k;
	fchk->set_items({ "Every minute", "Every 5 minutes", "Every 15 minutes", "Every 30 minutes",
			  "Every hour", "Only with Get Mail" }, ci);
	y += 30;
	Check *fbeep = new Check(w, L + 22, y, R - L - 22, 20, "Beep when new mail comes", set_.beep);
	tabs->add(1, fbeep);
	y += 24;
	Check *fread = new Check(w, L + 22, y, R - L - 22, 20, "Mark a message read when it's shown",
				 set_.mark_read);
	tabs->add(1, fread);
	y += 30;
	tabs->add(1, new Label(w, 20, y, W - 40, 14, "Drag the line between the list and the message"));
	tabs->add(1, new Label(w, 20, y + 14, W - 40, 14, "to make either one bigger."));

	// ---- Personalization ----
	y = y0;
	lab(2, 14, y, L - 20, "Your name:");
	Field *fname = new Field(w, L, y, R - L, 20); tabs->add(2, fname);
	y += 26;
	lab(2, 14, y, L - 20, "Signature:");
	TextEdit *fsig = new TextEdit(w, L, y, R - L, 66);
	tabs->add(2, fsig);
	fsig->set(set_.sig);
	y += 72;
	Check *fsn = new Check(w, L - 4, y, R - L, 20, "Add it to new messages", set_.sig_new);
	tabs->add(2, fsn);
	y += 21;
	Check *fsr = new Check(w, L - 4, y, R - L, 20, "Add it to replies and forwards", set_.sig_reply);
	tabs->add(2, fsr);
	y += 21;
	Check *fsa = new Check(w, L - 4, y, R - L, 20, "Put it above the quoted message", set_.sig_above);
	tabs->add(2, fsa);
	y += 25;
	Check *fq = new Check(w, L - 4, y, R - L, 20, "Quote the message in replies", set_.quote);
	tabs->add(2, fq);

	Button *save = new Button(w, W - 14 - 74, H - 14 - 20, 74, 20, "Save", true);
	Button *cancel = new Button(w, save->r.x - 16 - 66, H - 14 - 20, 66, 20, "Cancel");
	w->cancel = cancel;

	auto note_set = [=](int p) {
		vector<string> ls = wrap_text(PROVIDERS[p].note, W - 40);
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
	tabs->set(tab);
	if (tab == 0)
		w->set_focus(acc.email.empty() ? femail : fpass);

	int result = -1;
	save->on_click = [&] {
		if (femail->value().find('@') == string::npos || trim(fih->value()).empty() ||
		    trim(fsh->value()).empty()) {
			tabs->set(0);
			alert("Fill in your email address and the servers.");
			return;
		}
		result = 1;
	};
	cancel->on_click = [&] { result = 0; };
	w->on_close = [&] { result = 0; return true; };
	App::get().run_until([&] { return result >= 0 || w->closed; });
	bool reconnect = false;
	int side = layout_side;
	if (result == 1) {
		Account was = acc;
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
		// (only the servers, who you are to them: connected again)
		reconnect = was.email != acc.email || was.user != acc.user || was.pass != acc.pass ||
			    was.imap_host != acc.imap_host || was.imap_port != acc.imap_port ||
			    was.imap_sec != acc.imap_sec || was.smtp_host != acc.smtp_host ||
			    was.smtp_port != acc.smtp_port || was.smtp_sec != acc.smtp_sec ||
			    was.verify != acc.verify || cur.empty();
		side = flay->value == 1;
		int m = mins[fchk->value >= 0 ? fchk->value : 1];
		bool chk = m != set_.check_min;
		set_.check_min = m;
		set_.beep = fbeep->on;
		set_.mark_read = fread->on;
		set_.sig = fsig->text;
		while (!set_.sig.empty() && (set_.sig.back() == '\n' || set_.sig.back() == ' '))
			set_.sig.pop_back();
		set_.sig_new = fsn->on;
		set_.sig_reply = fsr->on;
		set_.sig_above = fsa->on;
		set_.quote = fq->on;
		if (chk)
			check_again();
	}
	w->close();
	delete w;
	if (result == 1) {
		if (side != layout_side)
			layout_set(side);	// (saves them all)
		else if (!prefs_save())
			alert("Couldn't save the settings in " + prefs_path() + ".");
		if (reconnect)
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
		compose_new(a, subj);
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
	m_window, m_draft, m_show[3], m_sort[3];

static void buttons_update()
{
	MsgInfo *m = selected_msg();
	b_reply->enable(m);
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
	a.enable(m_draft, front_compose() != NULL);
	buttons_update();
}

static void list_picked()
{
	int v = list->cur;
	if (v < 0 || !list->picked(v))
		return;
	if (v == (int)vis.size() && low_seq > 1) {
		list->sel.assign(list->sel.size(), 0);
		list->changed_row(v);
		list->cur = -1;
		older_load();
		return;
	}
	if (msg_at(v) && msg_at(v)->uid != shown_uid)
		message_show(msg_at(v)->uid);
	buttons_update();
}

// ---- the panes: the list above the message shown, or beside it ----

static Splitter *split;
#define SPLIT_W 5
#define TOP_Y 28		// (under the buttons)
#define STATUS_H 18

// the list's columns: beside, a row of two lines -- who and when, the
// subject under them -- as the list's narrow
static void list_cols()
{
	if (!layout_side) {
		list->cols = { { 14, -1 }, { 54, -1 }, { 132, -1 }, { 0, -1 } };
		list->row_h = font_h() + 1;
	} else {
		int who = list->r.w - 16 - 8 - 14 - 64;
		list->cols = { { 14, -1, 0 }, { who, -1, 0 }, { 64, 1, 0 }, { 14, -1, 1 }, { 0, -1, 1 } };
		list->row_h = 2 * (font_h() + 1) + 5;
	}
}

static string list_cell_shown(int r, int c)
{
	static const int beside[5] = { 0, 2, 1, -1, 3 };	// (list_cell's columns)
	if (!layout_side)
		return list_cell(r, c);
	return c < 5 && beside[c] >= 0 ? list_cell(r, beside[c]) : "";
}

static void pane_set(Widget *x, const Rect &r)
{
	if (x->r.x == r.x && x->r.y == r.y && x->r.w == r.w && x->r.h == r.h)
		return;
	x->r = r;
	x->moved();
}

static void layout()
{
	int W = win->w, bot = win->h - STATUS_H, ty = TOP_Y;
	if (!layout_side) {
		int lo = ty + 3 * (font_h() + 1) + 2, hi = bot - SPLIT_W - 60;
		int y = std::max(lo, std::min(hi, ty + split_h));
		pane_set(list, Rect(0, ty, W, y - ty));
		pane_set(split, Rect(0, y, W, SPLIT_W));
		pane_set(view, Rect(0, y + SPLIT_W, W, bot - y - SPLIT_W));
		split->lo = lo, split->hi = hi;
	} else {
		int lo = 150, hi = W - SPLIT_W - 170;
		int x = std::max(lo, std::min(hi, split_w));
		pane_set(list, Rect(0, ty, x, bot - ty));
		pane_set(split, Rect(x, ty, SPLIT_W, bot - ty));
		pane_set(view, Rect(x + SPLIT_W, ty, W - x - SPLIT_W, bot - ty));
		split->lo = lo, split->hi = hi;
	}
	list_cols();
	list->moved();		// (its rows' height, maybe: how many shown)
	list->make_visible(list->cur);
}

static void layout_again()
{
	layout();
	win->dirty(Rect(0, TOP_Y, win->w, win->h - STATUS_H - TOP_Y));
}

static void layout_set(int side)
{
	if (side == layout_side)
		return;
	layout_side = side;
	layout_again();
	prefs_save();
}

// ---- searching, sorting, showing some ----

static void list_menus()
{
	App &a = App::get();
	for (int k = 0; k < 3; k++) {
		a.check(m_show[k], show_only == k);
		a.check(m_sort[k], sort_by == k);
	}
}

static void found_status()
{
	if (find_text.empty() && !show_only) {
		status("");
		return;
	}
	char b[64];
	snprintf(b, sizeof b, "%u shown of %u.", (unsigned)vis.size(), (unsigned)msgs.size());
	status(b);
}

// the list again, kept on the message shown
static void list_again()
{
	list->top = 0;
	list_fill();
	int r = row_of_index(msg_index(shown_uid));
	if (r >= 0)
		list->make_visible(r);
	found_status();
	buttons_update();
}

static void show_set(int k)
{
	show_only = k;
	list_menus();
	list_again();
}

static void sort_set(int k)
{
	sort_by = k;
	list_menus();
	list_again();
	prefs_save();		// (kept: as it was last)
}

// the words in Search, as they're typed: the messages listed already, by
// who, to whom and the subject
static void find_now()
{
	find_t = 0;
	string t = lower(trim(search_f->value()));
	if (t == find_text)
		return;
	find_text = t;
	found.clear();
	list_again();
}

// Return in Search: the server looks through the whole folder, the
// messages' text too; those not listed yet fetched (the newest PAGE)
static void find_server()
{
	if (find_t) {
		App::get().cancel(find_t);
		find_t = 0;
	}
	find_now();
	if (find_text.empty() || cur.empty() || acc.email.empty())
		return;
	string name = cur, t = trim(search_f->value());
	vector<unsigned> have;
	for (size_t i = 0; i < msgs.size(); i++)
		have.push_back(msgs[i].uid);
	vector<unsigned> *u = new vector<unsigned>;
	vector<MsgInfo> *more = new vector<MsgInfo>;
	string *err = new string;
	status("Searching for \"" + t + "\"...");
	submit([name, t, have, u, more, err] {
		wstatus("Searching...");
		if (!with(name, [&] { return imap.search_text(t, *u); })) {
			*err = imap.err;
			return;
		}
		vector<unsigned> need;
		for (size_t i = 0; i < u->size(); i++)
			if (std::find(have.begin(), have.end(), (*u)[i]) == have.end())
				need.push_back((*u)[i]);
		std::sort(need.rbegin(), need.rend());
		if (need.size() > PAGE)
			need.resize(PAGE);
		if (need.empty())
			return;
		string set;
		for (size_t i = 0; i < need.size(); i++)
			set += (i ? "," : "") + std::to_string(need[i]);
		if (!with(name, [&] { more->clear(); return imap.headers(set, true, *more); }))
			*err = imap.err;
	}, [name, t, u, more, err] {
		if (name == cur && lower(t) == find_text) {
			if (!err->empty())
				say_failed("Couldn't search", *err);
			else {
				found = *u;
				for (size_t i = 0; i < more->size(); i++)
					if (msg_index((*more)[i].uid) < 0)
						msgs.push_back((*more)[i]);
				sort_msgs();
				list_again();
				if (vis.empty())
					status("Nothing found.");
			}
		}
		delete u;
		delete more;
		delete err;
	});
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
	else if (st == "account") prefs_open(0);
	else if (st == "prefs") prefs_open(atoi(arg.c_str()));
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
	} else if (st == "find") {	// (Search typed: the list narrowed)
		search_f->set(arg);
		find_now();
		fprintf(stderr, "find [%s]: %u shown\n", arg.c_str(), (unsigned)vis.size());
	} else if (st == "findall") {	// (and Return: the server's search)
		search_f->set(arg);
		find_server();
	} else if (st == "attach") {	// (a file attached to the last message: no dialog)
		if (!composes.empty()) {
			Compose *c = composes.back();
			struct stat sb;
			if (stat(arg.c_str(), &sb) == 0) {
				c->atts.push_back(Compose::Att{ arg, arg.substr(arg.rfind('/') + 1), (long long)sb.st_size });
				atts_show(c);
			}
			for (size_t i = 0; i < c->atts.size(); i++)
				fprintf(stderr, "att %s %s %lld\n", c->atts[i].name.c_str(), c->atts[i].path.c_str(),
					c->atts[i].size);
		}
	} else if (st == "geom") {
		fprintf(stderr, "geom list %d,%d %dx%d split %d,%d %dx%d view %d,%d %dx%d win %dx%d\n",
			list->r.x, list->r.y, list->r.w, list->r.h, split->r.x, split->r.y, split->r.w, split->r.h,
			view->r.x, view->r.y, view->r.w, view->r.h, win->w, win->h);
	} else if (st == "rows") {
		for (size_t r = 0; r < vis.size(); r++)
			fprintf(stderr, "  row %u: %s | %s\n", (unsigned)r, list_cell(r, 2).c_str(), list_cell(r, 3).c_str());
	} else if (st == "sort")
		sort_set(atoi(arg.c_str()));
	else if (st == "showonly")
		show_set(atoi(arg.c_str()));
	else if (st == "draft") {	// (the last message saved as a draft)
		if (!composes.empty())
			draft_save(composes.back());
	} else if (st == "drafts") {	// (the Drafts folder shown)
		const Folder *f = folder_by_special("\\Drafts");
		if (f)
			folder_load(f->name);
	} else if (st == "opendraft") {
		int k = atoi(arg.c_str()) - 1;
		if (msg_at(k))
			draft_open(msg_at(k)->uid);
	} else if (st == "compose") {	// (the last message's fields)
		if (!composes.empty()) {
			Compose *c = composes.back();
			fprintf(stderr, "compose to=[%s] cc=[%s] subj=[%s] mid=%s uid=%u\n---\n%s\n---\n",
				c->to->value().c_str(), c->cc->value().c_str(), c->subj->value().c_str(),
				c->draft_mid.c_str(), c->draft_uid, c->ed->text.c_str());
		}
	} else if (st == "closecompose") {
		if (!composes.empty())
			compose_close(composes.back());
	} else if (st == "beside" || st == "above")
		layout_set(st == "beside");
	else if (st == "split") {
		split->on_moved(atoi(arg.c_str()));
		fprintf(stderr, "list %d,%d %dx%d view %d,%d %dx%d split %d,%d %dx%d\n", list->r.x, list->r.y,
			list->r.w, list->r.h, view->r.x, view->r.y, view->r.w, view->r.h, split->r.x, split->r.y,
			split->r.w, split->r.h);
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
	win = new Window(W, H, "NugMail", NUG_GROW | NUG_MAXIMIZED);	// (maximized: Restore Size, this size)
	nug_min_size(win->id, 440, 200);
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
		{ "New", [] { compose_new(); }, NULL },
		{ "Reply", [] { reply(false, false); }, &b_reply },
		// (Reply All: the Message menu's -- the room here the folders' and Search's)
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
	int sw = std::min(130, (W - x - 12) / 2);	// (Search, at the right: half what's left, at most)
	folder_ch = new Popup(win, x + 2, 4, W - x - 6 - sw - 6, bh);
	search_f = new Field(win, W - 6 - sw, 4, sw, bh, 120);
	search_f->hint = "Search";
	search_f->anchor = A_RIGHT | A_TOP;
	search_f->on_change = [] {	// (as it's typed: a moment after the last key)
		if (find_t)
			App::get().cancel(find_t);
		find_t = App::get().after(300, find_now);
	};
	search_f->on_enter = find_server;
	folder_ch->anchor = A_LEFT | A_RIGHT | A_TOP;
	folder_ch->on_change = [] {
		int v = folder_ch->value;
		if (v >= 0 && v < (int)folder_items.size() && folders[folder_items[v]].name != cur)
			folder_load(folders[folder_items[v]].name);
	};

	int ty = bh + 8, lh = 90, sh = 18;
	list = new List(win, 0, ty, W, lh);
	list->cols = { { 14, -1 }, { 54, -1 }, { 132, -1 }, { 0, -1 } };
	list->count = [] { return (int)vis.size() + (low_seq > 1 ? 1 : 0); };
	list->cell = list_cell_shown;
	list->bold = [](int r) { return msg_at(r) && !msg_at(r)->seen; };
	list->on_select = list_picked;
	list->on_open = [](int r) {
		if (msg_at(r) && in_drafts())
			draft_open(msg_at(r)->uid);	// (to go on writing)
		else if (msg_at(r))
			message_window(msg_at(r)->uid);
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
	list->anchor = 0;		// (layout's: the panes, on_size)
	split = new Splitter(win, 0, ty + lh, W, SPLIT_W);
	split->anchor = 0;
	split->on_moved = [](int pos) {
		if (layout_side)
			split_w = pos;
		else
			split_h = pos - TOP_Y;
		layout_again();
		prefs_save();
	};
	view = new TextView(win, 0, ty + lh + SPLIT_W, W, H - ty - lh - SPLIT_W - sh);
	view->anchor = 0;
	win->on_size = [](int, int) { layout(); };
	view->on_link = link_open;
	statusbar = new Label(win, 4, H - sh, W - 8, sh, "");
	statusbar->anchor = A_LEFT | A_RIGHT | A_BOTTOM;

	int mf = NUG_FILE;
	app.item(mf, "New Message", 'N', [] { compose_new(); });
	m_send = app.item(mf, "Send Message", 'D', [] { Compose *k = front_compose(); if (k) compose_send(k); });
	m_draft = app.item(mf, "Save as Draft", 'S', [] { Compose *k = front_compose(); if (k) draft_save(k); });
	app.item(mf, "Get Mail", 'G', [] { mail_get(false); });
	app.item(mf, "-", 0, NULL);
	app.item(mf, "Preferences...", ',', [] { prefs_open(0); });
	int mm = app.menu("Message");
	m_window = app.item(mm, "Open in a Window", 'O', [] {
		MsgInfo *m = selected_msg();
		if (m && in_drafts())
			draft_open(m->uid);
		else if (m)
			message_window(m->uid);
	});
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
	// (Mailbox: what's listed, and the folders -- no View menu: the panes
	// are Preferences', and the menu bar has room for four menus)
	int mb = app.menu("Mailbox");
	app.item(mb, "Search", 'F', [] { win->set_focus(search_f); });
	app.item(mb, "-", 0, NULL);
	m_show[0] = app.item(mb, "Show All Messages", 0, [] { show_set(0); });
	m_show[1] = app.item(mb, "Show Unread Only", 0, [] { show_set(1); });
	m_show[2] = app.item(mb, "Show Flagged Only", 0, [] { show_set(2); });
	app.item(mb, "-", 0, NULL);
	m_sort[0] = app.item(mb, "Sort by Date", 0, [] { sort_set(0); });
	m_sort[1] = app.item(mb, "Sort by Sender", 0, [] { sort_set(1); });
	m_sort[2] = app.item(mb, "Sort by Subject", 0, [] { sort_set(2); });
	app.item(mb, "-", 0, NULL);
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
	layout();
	list_menus();
	if (acc.email.empty() || acc.imap_host.empty()) {
		vector<Para> ps(2);
		ps[0].spans.push_back(Span{ "Welcome to NugMail", S_BOLD, "" });
		ps[1].space = 6;
		ps[1].spans.push_back(Span{ "Set up your mail account (File > Preferences...): Gmail, iCloud, "
					    "Yahoo, AOL, Fastmail, Zoho, GMX, mail.com, or any IMAP server.", 0, "" });
		view->set(ps);
		if (!getenv("NUGMAIL_TEST"))
			app.after(300, [] { prefs_open(0); });
	} else
		connect_all();
	check_again();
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
