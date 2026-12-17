// smtp.cxx: NugMail's sending (smtp.h)
#include "smtp.h"
#include "mime.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using std::string;

// a reply, its lines all ("250-...", then "250 ..."): its code, its words
static int reply(struct net *n, string &words)
{
	char line[1024];
	words.clear();
	for (;;) {
		int k = net_getline(n, line, sizeof line);
		if (k < 0)
			return -1;
		if (k >= 4)
			words += string(line + 4) + "\n";
		if (k < 4 || line[3] != '-')
			return atoi(line);
	}
}

static int say(struct net *n, const string &c, string &words)
{
	if (net_write(n, c.data(), c.size()) < 0 || net_write(n, "\r\n", 2) < 0)
		return -1;
	return reply(n, words);
}

static bool bad(struct net *n, string &err, const string &what, const string &words)
{
	err = what + (words.empty() ? "" : ": " + trim(words));
	if (n)
		net_close(n);
	return false;
}

static bool send1(const string &host, int port, int sec, bool verify, const string &user,
		  const string &pass, const string &from, const std::vector<string> &rcpts,
		  const string &msg, string &err, bool &refused, bool &auth_refused)
{
	char e[200];
	string w;
	refused = false;
	auth_refused = false;
	struct net *n = net_open(host.c_str(), port, sec == 1, verify, e, sizeof e);
	if (!n) {
		err = e;
		return false;
	}
	if (reply(n, w) != 220)
		return bad(n, err, "The mail server (SMTP) didn't answer", w);
	if (say(n, "EHLO nugget", w) != 250)
		return bad(n, err, "The mail server didn't say hello", w);
	if (sec == 2) {
		if (say(n, "STARTTLS", w) != 220)
			return bad(n, err, "The mail server wouldn't start TLS", w);
		int r = net_starttls(n, e, sizeof e, verify);
		if (r) {
			refused = r > 0;
			return bad(n, err, e, "");
		}
		if (say(n, "EHLO nugget", w) != 250)
			return bad(n, err, "The mail server didn't say hello", w);
	}
	if (!user.empty()) {
		bool plain = w.find("PLAIN") != string::npos || w.find("LOGIN") == string::npos;
		int r;
		if (plain)
			r = say(n, "AUTH PLAIN " + b64_encode(string(1, '\0') + user + string(1, '\0') + pass), w);
		else if ((r = say(n, "AUTH LOGIN", w)) == 334 && (r = say(n, b64_encode(user), w)) == 334)
			r = say(n, b64_encode(pass), w);
		if (r != 235) {
			// (what was sent, the password only counted: a name or a
			// password not as the person thinks shows at once)
			bad(n, err, "The mail server refused the name and password", w);
			auth_refused = true;
			err += " (sent as " + user + ", with a password of " + std::to_string(pass.size()) + " characters)";
			return false;
		}
	}
	if (say(n, "MAIL FROM:<" + from + ">", w) != 250)
		return bad(n, err, "The mail server refused the sender", w);
	for (size_t i = 0; i < rcpts.size(); i++) {
		int r = say(n, "RCPT TO:<" + rcpts[i] + ">", w);
		if (r != 250 && r != 251)
			return bad(n, err, "The mail server refused " + rcpts[i], w);
	}
	if (say(n, "DATA", w) != 354)
		return bad(n, err, "The mail server wouldn't take the message", w);
	// (the message, each line's leading dot doubled)
	string d;
	d.reserve(msg.size() + 64);
	bool bol = true;
	for (size_t i = 0; i < msg.size(); i++) {
		if (bol && msg[i] == '.')
			d += '.';
		d += msg[i];
		bol = msg[i] == '\n';
	}
	if (!bol)
		d += "\r\n";
	d += ".\r\n";
	if (net_write(n, d.data(), d.size()) < 0 || reply(n, w) != 250)
		return bad(n, err, "The mail server didn't take the message", w);
	say(n, "QUIT", w);
	net_close(n);
	return true;
}

bool smtp_send(const string &host, int port, int sec, bool verify, const string &user,
	       const string &pass, const string &from, const std::vector<string> &rcpts,
	       const string &msg, string &err)
{
	bool refused, auth_refused;
	string u = user;
	for (int i = 0; i < 3; i++) {
		if (send1(host, port, sec, verify, u, pass, from, rcpts, msg, err, refused, auth_refused)) {
			err.clear();	// (an earlier try's, gone)
			return true;
		}
		// (a user name of its own refused: the address, once -- Gmail's
		// IMAP takes a name its SMTP won't, which wants the whole address)
		if (auth_refused && u != from && from.find('@') != string::npos) {
			u = from;
			continue;
		}
		if (!refused)
			return false;
	}
	return false;
}
