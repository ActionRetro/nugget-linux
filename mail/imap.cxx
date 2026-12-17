// imap.cxx: NugMail's IMAP client (imap.h)
#include "imap.h"
#include "mime.h"
#include "net.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <ctype.h>

using std::string;
using std::vector;

bool IVal::is(const char *a) const
{
	return t == ATOM && !strcasecmp(s.c_str(), a);
}

const IVal *IVal::after(const char *key) const
{
	for (size_t i = 0; i + 1 < l.size(); i++)
		if (l[i].t == ATOM && !strcasecmp(l[i].s.c_str(), key))
			return &l[i + 1];
	return NULL;
}

// ---- a response's values ----

static void parse_one(const string &b, size_t &i, IVal &v)
{
	size_t n = b.size();
	char c = b[i];
	if (c == '(') {
		v.t = IVal::LIST;
		i++;
		for (;;) {
			while (i < n && b[i] == ' ')
				i++;
			if (i >= n)
				return;
			if (b[i] == ')') {
				i++;
				return;
			}
			v.l.push_back(IVal());
			parse_one(b, i, v.l.back());
		}
	}
	if (c == '"') {
		v.t = IVal::STR;
		for (i++; i < n && b[i] != '"'; i++) {
			if (b[i] == '\\' && i + 1 < n)
				i++;
			v.s += b[i];
		}
		i++;
		return;
	}
	if (c == '{') {			// a literal: {N}CRLF and N bytes (read_resp's)
		size_t e = b.find('}', i);
		size_t len = strtoul(b.c_str() + i + 1, NULL, 10);
		v.t = IVal::STR;
		i = e + 1;
		if (i < n && b[i] == '\r')
			i++;
		if (i < n && b[i] == '\n')
			i++;
		v.s = b.substr(i, len);
		i += len;
		return;
	}
	// an atom: BODY[HEADER.FIELDS (A B)]<0> whole
	v.t = IVal::ATOM;
	int br = 0;
	while (i < n) {
		c = b[i];
		if (c == '[')
			br++;
		else if (c == ']')
			br--;
		else if (!br && (c == ' ' || c == '(' || c == ')' || c == '\r' || c == '\n'))
			break;
		v.s += c;
		i++;
	}
	if (v.s.empty())		// (something unexpected: past it)
		i++;
	if (!strcasecmp(v.s.c_str(), "NIL"))
		v.t = IVal::NIL;
}

void parse_values(const string &b, size_t &i, vector<IVal> &out)
{
	while (i < b.size()) {
		while (i < b.size() && b[i] == ' ')
			i++;
		if (i >= b.size() || b[i] == '\r' || b[i] == '\n')
			break;
		out.push_back(IVal());
		parse_one(b, i, out.back());
	}
}

// ---- the connection ----

bool Imap::fail(const string &why)
{
	err = why;
	return false;
}

// one response, its literals in it ({N}CRLF and the bytes), CRLF off its end
bool Imap::read_resp(string &buf)
{
	static char line[16384];
	buf.clear();
	for (;;) {
		int k = net_getline(n, line, sizeof line);
		if (k < 0) {
			close();
			return fail("The connection to the mail server was lost.");
		}
		buf.append(line, k);
		// (a literal at the line's end: {123} or {123+})
		if (k > 2 && line[k - 1] == '}') {
			int j = k - 2;
			if (line[j] == '+')
				j--;
			while (j > 0 && isdigit((unsigned char)line[j]))
				j--;
			if (line[j] == '{') {
				size_t len = strtoul(line + j + 1, NULL, 10);
				buf += "\r\n";
				size_t at = buf.size();
				buf.resize(at + len);
				if (len && net_read(n, &buf[at], (int)len) < 0) {
					close();
					return fail("The connection to the mail server was lost.");
				}
				continue;
			}
		}
		return true;
	}
}

// a command, sent and answered: untagged's kept; true if OK
bool Imap::cmd(const string &c)
{
	if (!n)
		return fail("Not connected.");
	char t[16];
	snprintf(t, sizeof t, "N%u", ++tag);
	untagged.clear();
	if (net_printf(n, "%s ", t) < 0 || net_write(n, c.data(), c.size()) < 0 ||
	    net_write(n, "\r\n", 2) < 0) {
		close();
		return fail("The connection to the mail server was lost.");
	}
	string r;
	for (;;) {
		if (!read_resp(r))
			return false;
		if (r.compare(0, 2, "* ") == 0) {
			size_t i = 2;
			untagged.push_back(vector<IVal>());
			parse_values(r, i, untagged.back());
			vector<IVal> &u = untagged.back();
			if (u.size() >= 2 && u[1].is("EXISTS"))
				exists = strtoul(u[0].s.c_str(), NULL, 10);
			if (u.size() >= 2 && u[1].is("EXPUNGE") && exists > 0)	// (one gone: the rest move up)
				exists--;
			if (u.size() >= 1 && u[0].is("BYE") && c != "LOGOUT") {
				close();
				return fail("The server closed the connection: " + r.substr(6));
			}
			continue;
		}
		if (r.compare(0, strlen(t), t) == 0 && r.size() > strlen(t) && r[strlen(t)] == ' ') {
			string rest = r.substr(strlen(t) + 1);
			if (!strncasecmp(rest.c_str(), "OK", 2))
				return true;
			// (its words: past "NO " and any [CODE])
			string w = rest.size() > 3 ? rest.substr(3) : rest;
			if (!w.empty() && w[0] == '[') {
				size_t e = w.find("] ");
				if (e != string::npos)
					w = w.substr(e + 2);
			}
			return fail(w);
		}
		// ("+": a continuation not asked for -- nothing to give)
	}
}

string Imap::q(const string &s)
{
	string r = "\"";
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '"' || s[i] == '\\')
			r += '\\';
		r += s[i];
	}
	return r + "\"";
}

bool Imap::open(const string &host, int port, int sec, bool verify, const string &user,
		const string &pass)
{
	for (int tries = 0; tries < 3; tries++)		// (STARTTLS refused: again, the next tier)
		if (open1(host, port, sec, verify, user, pass) || err != "refused")
			return n != 0;
	return fail("The server refused every kind of TLS offered.");
}

bool Imap::open1(const string &host, int port, int sec, bool verify, const string &user,
		 const string &pass)
{
	char e[200];
	close();
	n = net_open(host.c_str(), port, sec == 1, verify, e, sizeof e);
	if (!n)
		return fail(e);
	string r;
	if (!read_resp(r))
		return false;
	if (r.compare(0, 4, "* OK") && r.compare(0, 9, "* PREAUTH")) {
		close();
		return fail("Not a mail (IMAP) server: " + r.substr(0, 60));
	}
	if (sec == 2) {
		if (!cmd("STARTTLS")) {
			close();
			return fail("The server wouldn't start TLS: " + err);
		}
		int r = net_starttls(n, e, sizeof e, verify);
		if (r) {
			close();
			return fail(r > 0 ? "refused" : e);
		}
	}
	if (!cmd("LOGIN " + q(user) + " " + q(pass))) {
		string w = err;
		close();
		return fail("The server refused the name and password: " + w + " (sent as " + user +
			    ", with a password of " + std::to_string(pass.size()) + " characters)");
	}
	// (what it can do: MOVE, UIDPLUS)
	if (cmd("CAPABILITY"))
		for (size_t i = 0; i < untagged.size(); i++)
			if (!untagged[i].empty() && untagged[i][0].is("CAPABILITY"))
				for (size_t k = 1; k < untagged[i].size(); k++) {
					if (untagged[i][k].is("MOVE"))
						has_move = true;
					if (untagged[i][k].is("UIDPLUS"))
						has_uidplus = true;
				}
	selected.clear();
	return true;
}

void Imap::close()
{
	if (n) {
		net_close(n);
		n = NULL;
	}
	selected.clear();
}

bool Imap::list(vector<Folder> &out)
{
	out.clear();
	if (!cmd("LIST \"\" \"*\""))
		return false;
	for (size_t i = 0; i < untagged.size(); i++) {
		vector<IVal> &u = untagged[i];
		if (u.size() < 4 || !u[0].is("LIST"))
			continue;
		Folder f;
		f.noselect = false;
		f.delim = u[2].t == IVal::STR && !u[2].s.empty() ? u[2].s[0] : '/';
		f.name = u[3].s;
		for (size_t k = 0; k < u[1].l.size(); k++) {
			const string &a = u[1].l[k].s;
			if (!strcasecmp(a.c_str(), "\\Noselect") || !strcasecmp(a.c_str(), "\\NonExistent"))
				f.noselect = true;
			static const char *sp[] = { "\\Sent", "\\Trash", "\\Junk", "\\Drafts", "\\All",
						    "\\Archive", "\\Flagged", 0 };
			for (int j = 0; sp[j]; j++)
				if (!strcasecmp(a.c_str(), sp[j]))
					f.special = sp[j];
		}
		f.show = mutf7_decode(f.name);
		if (!strcasecmp(f.name.c_str(), "INBOX"))
			f.show = "Inbox";
		out.push_back(f);
	}
	return true;
}

bool Imap::select(const string &mbox)
{
	selected.clear();
	exists = uidvalidity = 0;
	if (!cmd("SELECT " + q(mbox)))
		return false;
	selected = mbox;
	return true;
}

bool Imap::noop()
{
	return cmd("NOOP");
}

static string field(const Headers &h, const char *name)
{
	return h.get(name);
}

bool Imap::headers(const string &set, bool uid, vector<MsgInfo> &out)
{
	if (!cmd(string(uid ? "UID " : "") + "FETCH " + set +
		 " (UID FLAGS INTERNALDATE RFC822.SIZE BODY.PEEK[HEADER.FIELDS (FROM TO CC "
		 "REPLY-TO SUBJECT DATE MESSAGE-ID REFERENCES IN-REPLY-TO)])"))
		return false;
	for (size_t i = 0; i < untagged.size(); i++) {
		vector<IVal> &u = untagged[i];
		if (u.size() < 3 || !u[1].is("FETCH") || u[2].t != IVal::LIST)
			continue;
		const IVal &f = u[2];
		MsgInfo m;
		m.seq = strtoul(u[0].s.c_str(), NULL, 10);
		m.uid = m.size = 0;
		m.seen = m.flagged = m.answered = false;
		m.when = 0;
		for (size_t k = 0; k + 1 < f.l.size(); k += 2) {
			const IVal &key = f.l[k], &v = f.l[k + 1];
			if (key.is("UID"))
				m.uid = strtoul(v.s.c_str(), NULL, 10);
			else if (key.is("RFC822.SIZE"))
				m.size = strtoul(v.s.c_str(), NULL, 10);
			else if (key.is("INTERNALDATE"))
				m.when = imap_date(v.s.c_str());
			else if (key.is("FLAGS"))
				for (size_t j = 0; j < v.l.size(); j++) {
					if (v.l[j].is("\\Seen")) m.seen = true;
					if (v.l[j].is("\\Flagged")) m.flagged = true;
					if (v.l[j].is("\\Answered")) m.answered = true;
				}
			else if (key.t == IVal::ATOM && !strncasecmp(key.s.c_str(), "BODY[", 5)) {
				Headers h;
				h.parse(v.s);
				m.from = field(h, "from");
				m.to = field(h, "to");
				m.cc = field(h, "cc");
				m.replyto = field(h, "reply-to");
				m.subject = header_decode(field(h, "subject"));
				m.date = field(h, "date");
				m.msgid = field(h, "message-id");
				m.refs = field(h, "references");
				m.inreplyto = field(h, "in-reply-to");
			}
		}
		if (m.uid)
			out.push_back(m);
	}
	return true;
}

// ---- BODYSTRUCTURE ----

void parse_structure(const IVal &v, const string &id, Part &p)
{
	p.size = 0;
	if (v.t != IVal::LIST || v.l.empty())
		return;
	if (v.l[0].t == IVal::LIST) {		// multipart: its parts, then its subtype
		p.type = "multipart";
		size_t k = 0;
		for (; k < v.l.size() && v.l[k].t == IVal::LIST; k++) {
			char n[12];
			snprintf(n, sizeof n, "%u", (unsigned)k + 1);
			p.kids.push_back(Part());
			parse_structure(v.l[k], id.empty() ? n : id + "." + n, p.kids.back());
		}
		if (k < v.l.size())
			p.subtype = lower(v.l[k].s);
		p.id = id;
		return;
	}
	p.id = id.empty() ? "1" : id;		// (a single part: "1", as IMAP has it)
	p.type = lower(v.l[0].s);
	p.subtype = v.l.size() > 1 ? lower(v.l[1].s) : "";
	if (v.l.size() > 2 && v.l[2].t == IVal::LIST)
		for (size_t k = 0; k + 1 < v.l[2].l.size(); k += 2) {
			string a = lower(v.l[2].l[k].s);
			if (a == "charset")
				p.charset = v.l[2].l[k + 1].s;
			if (a == "name")
				p.name = header_decode(v.l[2].l[k + 1].s);
		}
	if (v.l.size() > 5)
		p.enc = lower(v.l[5].s);
	if (v.l.size() > 6)
		p.size = strtoul(v.l[6].s.c_str(), NULL, 10);
	// (the disposition: text has lines first, message/rfc822 more; look for
	// a list whose first is a string and second a list of parameters)
	for (size_t k = 7; k < v.l.size(); k++) {
		const IVal &d = v.l[k];
		if (d.t == IVal::LIST && d.l.size() == 2 && d.l[0].t == IVal::STR &&
		    (d.l[1].t == IVal::LIST || d.l[1].t == IVal::NIL)) {
			p.disp = lower(d.l[0].s);
			for (size_t j = 0; j + 1 < d.l[1].l.size(); j += 2)
				if (!strcasecmp(d.l[1].l[j].s.c_str(), "filename"))
					p.name = header_decode(d.l[1].l[j + 1].s);
			break;
		}
	}
}

bool Imap::structure(unsigned uid, Part &out)
{
	char c[64];
	snprintf(c, sizeof c, "UID FETCH %u (BODYSTRUCTURE)", uid);
	if (!cmd(c))
		return false;
	for (size_t i = 0; i < untagged.size(); i++) {
		vector<IVal> &u = untagged[i];
		if (u.size() < 3 || !u[1].is("FETCH"))
			continue;
		const IVal *b = u[2].after("BODYSTRUCTURE");
		if (b) {
			out = Part();
			parse_structure(*b, "", out);
			return true;
		}
	}
	return fail("The message is gone.");
}

bool Imap::body_part(unsigned uid, const string &part, string &out)
{
	char c[80];
	snprintf(c, sizeof c, "UID FETCH %u (BODY.PEEK[%s])", uid, part.c_str());
	if (!cmd(c))
		return false;
	for (size_t i = 0; i < untagged.size(); i++) {
		vector<IVal> &u = untagged[i];
		if (u.size() < 3 || !u[1].is("FETCH"))
			continue;
		const IVal &f = u[2];
		for (size_t k = 0; k + 1 < f.l.size(); k += 2)
			if (f.l[k].t == IVal::ATOM && !strncasecmp(f.l[k].s.c_str(), "BODY[", 5)) {
				out = f.l[k + 1].s;
				return true;
			}
	}
	return fail("The message is gone.");
}

bool Imap::store(unsigned uid, bool add, const char *flags)
{
	char c[100];
	snprintf(c, sizeof c, "UID STORE %u %cFLAGS.SILENT (%s)", uid, add ? '+' : '-', flags);
	return cmd(c);
}

bool Imap::copy(unsigned uid, const string &to)
{
	char c[40];
	snprintf(c, sizeof c, "UID COPY %u ", uid);
	return cmd(c + q(to));
}

bool Imap::expunge_uid(unsigned uid)
{
	if (has_uidplus) {
		char c[40];
		snprintf(c, sizeof c, "UID EXPUNGE %u", uid);
		return cmd(c);
	}
	return cmd("EXPUNGE");
}

bool Imap::move(unsigned uid, const string &to)
{
	if (has_move) {
		char c[40];
		snprintf(c, sizeof c, "UID MOVE %u ", uid);
		return cmd(c + q(to));
	}
	return copy(uid, to) && store(uid, true, "\\Deleted") && expunge_uid(uid);
}

bool Imap::create(const string &m) { return cmd("CREATE " + q(m)); }
bool Imap::rename(const string &a, const string &b) { return cmd("RENAME " + q(a) + " " + q(b)); }
bool Imap::remove(const string &m) { return cmd("DELETE " + q(m)); }

bool Imap::append(const string &mbox, const char *flags, const string &msg)
{
	appended = 0;
	if (!n)
		return fail("Not connected.");
	char t[16], lit[40];
	snprintf(t, sizeof t, "N%u", ++tag);
	snprintf(lit, sizeof lit, " {%u}\r\n", (unsigned)msg.size());
	string c = string(t) + " APPEND " + q(mbox) + " (" + flags + ")" + lit;
	if (net_write(n, c.data(), c.size()) < 0)
		return fail("The connection to the mail server was lost.");
	string r;
	if (!read_resp(r))
		return false;
	if (r.empty() || r[0] != '+')
		return fail("The server wouldn't take the message: " + r);
	if (net_write(n, msg.data(), msg.size()) < 0 || net_write(n, "\r\n", 2) < 0)
		return fail("The connection to the mail server was lost.");
	for (;;) {
		if (!read_resp(r))
			return false;
		if (r.compare(0, strlen(t), t) == 0) {
			if (r.find(" OK") == strlen(t)) {
				// ("[APPENDUID validity uid]": UIDPLUS's, where it went)
				size_t a = r.find("[APPENDUID ");
				if (a != string::npos) {
					const char *p = strchr(r.c_str() + a + 11, ' ');
					if (p)
						appended = strtoul(p + 1, NULL, 10);
				}
				return true;
			}
			return fail(r.substr(strlen(t) + 1));
		}
	}
}

bool Imap::search_msgid(const string &msgid, vector<unsigned> &uids)
{
	return search("HEADER Message-ID " + q(msgid), uids);
}

bool Imap::search_text(const string &text, vector<unsigned> &uids)
{
	// (UTF-8 said, for words not in ASCII; a server that won't: as ASCII)
	bool ascii = true;
	for (size_t i = 0; i < text.size(); i++)
		if ((unsigned char)text[i] >= 0x80)
			ascii = false;
	if (!ascii && search("CHARSET UTF-8 TEXT " + q(text), uids))
		return true;
	return search("TEXT " + q(text), uids);
}

bool Imap::search(const string &criteria, vector<unsigned> &uids)
{
	uids.clear();
	if (!cmd("UID SEARCH " + criteria))
		return false;
	for (size_t i = 0; i < untagged.size(); i++) {
		const vector<IVal> &u = untagged[i];
		if (u.empty() || !u[0].is("SEARCH"))
			continue;
		for (size_t k = 1; k < u.size(); k++)
			if (unsigned v = strtoul(u[k].s.c_str(), NULL, 10))
				uids.push_back(v);
	}
	return true;
}
