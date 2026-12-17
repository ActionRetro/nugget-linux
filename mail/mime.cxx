// mime.cxx: NugMail's message pieces (mime.h)
#include "mime.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

using std::string;

string lower(const string &s)
{
	string r = s;
	for (size_t i = 0; i < r.size(); i++)
		r[i] = tolower((unsigned char)r[i]);
	return r;
}

string trim(const string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && isspace((unsigned char)s[a]))
		a++;
	while (b > a && isspace((unsigned char)s[b - 1]))
		b--;
	return s.substr(a, b - a);
}

static int hexv(int c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return -1;
}

string qp_decode(const string &s, bool header)
{
	string r;
	r.reserve(s.size());
	for (size_t i = 0; i < s.size(); i++) {
		char c = s[i];
		if (c == '=' ) {
			if (i + 2 < s.size() + 0 && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
				r += (char)(hexv(s[i + 1]) << 4 | hexv(s[i + 2]));
				i += 2;
				continue;
			}
			// (a soft line break: "=" at a line's end, spaces before it allowed)
			size_t j = i + 1;
			while (j < s.size() && (s[j] == ' ' || s[j] == '\t'))
				j++;
			if (j < s.size() && s[j] == '\r')
				j++;
			if (j < s.size() && s[j] == '\n') {
				i = j;
				continue;
			}
			if (j >= s.size()) {
				i = j;
				continue;
			}
			r += c;
		} else if (c == '_' && header)
			r += ' ';
		else
			r += c;
	}
	return r;
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

string b64_decode(const string &s)
{
	static signed char t[256];
	static bool made;
	if (!made) {
		memset(t, -1, sizeof t);
		for (int i = 0; i < 64; i++)
			t[(unsigned char)B64[i]] = i;
		made = true;
	}
	string r;
	r.reserve(s.size() * 3 / 4);
	unsigned v = 0;
	int bits = 0;
	for (size_t i = 0; i < s.size(); i++) {
		int d = t[(unsigned char)s[i]];
		if (d < 0) {
			if (s[i] == '=')
				break;
			continue;
		}
		v = v << 6 | d;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			r += (char)(v >> bits);
		}
	}
	return r;
}

string b64_encode(const string &s)
{
	string r;
	size_t i;
	r.reserve(s.size() / 3 * 4 + 4);	// (an attachment's: megabytes, not grown a bit at a time)
	for (i = 0; i + 2 < s.size(); i += 3) {
		unsigned v = (unsigned char)s[i] << 16 | (unsigned char)s[i + 1] << 8 | (unsigned char)s[i + 2];
		r += B64[v >> 18]; r += B64[v >> 12 & 63]; r += B64[v >> 6 & 63]; r += B64[v & 63];
	}
	if (i < s.size()) {
		unsigned v = (unsigned char)s[i] << 16;
		if (i + 1 < s.size())
			v |= (unsigned char)s[i + 1] << 8;
		r += B64[v >> 18]; r += B64[v >> 12 & 63];
		r += i + 1 < s.size() ? B64[v >> 6 & 63] : '=';
		r += '=';
	}
	return r;
}

string cte_decode(const string &s, const string &enc)
{
	string e = lower(enc);
	if (e == "base64")
		return b64_decode(s);
	if (e == "quoted-printable")
		return qp_decode(s);
	return s;
}

// ---- charsets ----

static void put_utf8(string &r, unsigned c)
{
	if (c < 0x80)
		r += (char)c;
	else if (c < 0x800) {
		r += (char)(0xC0 | c >> 6);
		r += (char)(0x80 | (c & 63));
	} else if (c < 0x10000) {
		r += (char)(0xE0 | c >> 12);
		r += (char)(0x80 | (c >> 6 & 63));
		r += (char)(0x80 | (c & 63));
	} else {
		r += (char)(0xF0 | c >> 18);
		r += (char)(0x80 | (c >> 12 & 63));
		r += (char)(0x80 | (c >> 6 & 63));
		r += (char)(0x80 | (c & 63));
	}
}

static const unsigned short cp1252[32] = {
	0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039,
	0x0152, 0x8D, 0x017D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178
};

// (a UTF-8 string's bad bytes taken as Windows-1252's: what a mislabeled
// message usually is)
static string utf8_fix(const string &s)
{
	string r;
	size_t i = 0, n = s.size();
	const unsigned char *p = (const unsigned char *)s.data();
	while (i < n) {
		unsigned c = p[i];
		int k = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
		bool ok = k >= 0 && i + k < n;
		for (int j = 1; ok && j <= k; j++)
			ok = (p[i + j] & 0xC0) == 0x80;
		if (ok) {
			r.append(s, i, k + 1);
			i += k + 1;
		} else {
			put_utf8(r, c >= 0x80 && c < 0xA0 ? cp1252[c - 0x80] : c);
			i++;
		}
	}
	return r;
}

string to_utf8(const string &s, const string &charset)
{
	string cs = lower(trim(charset));
	bool ascii = true;
	for (size_t i = 0; i < s.size() && ascii; i++)
		ascii = !((unsigned char)s[i] & 0x80);
	if (ascii)
		return s;
	if (cs.empty() || cs == "utf-8" || cs == "utf8" || cs == "us-ascii" || cs == "ascii")
		return utf8_fix(s);
	bool w1252 = cs == "windows-1252" || cs == "cp1252" || cs == "iso-8859-1" ||
		     cs == "latin1" || cs == "iso8859-1" || cs == "iso_8859-1";
	bool l9 = cs == "iso-8859-15" || cs == "latin9";
	string r;
	r.reserve(s.size() + s.size() / 4);
	for (size_t i = 0; i < s.size(); i++) {
		unsigned c = (unsigned char)s[i];
		if (c < 0x80)
			r += (char)c;
		else if (w1252 || l9) {
			if (w1252 && c < 0xA0)
				c = cp1252[c - 0x80];	// (Latin-1's controls: Windows' as everyone does)
			if (l9) {
				switch (c) {
				case 0xA4: c = 0x20AC; break; case 0xA6: c = 0x160; break;
				case 0xA8: c = 0x161; break; case 0xB4: c = 0x17D; break;
				case 0xB8: c = 0x17E; break; case 0xBC: c = 0x152; break;
				case 0xBD: c = 0x153; break; case 0xBE: c = 0x178; break;
				}
			}
			put_utf8(r, c);
		} else
			r += '?';		// (a charset we don't have)
	}
	return r;
}

// ---- headers ----

string header_decode(const string &in)
{
	// unfolded first
	string s;
	for (size_t i = 0; i < in.size(); i++) {
		if (in[i] == '\r')
			continue;
		if (in[i] == '\n') {
			if (i + 1 < in.size() && (in[i + 1] == ' ' || in[i + 1] == '\t'))
				continue;
			continue;
		}
		s += in[i] == '\t' ? ' ' : in[i];
	}
	string r;
	size_t i = 0;
	bool last_word = false;
	string pend_ws;
	while (i < s.size()) {
		if (s.compare(i, 2, "=?") == 0) {
			size_t q1 = s.find('?', i + 2);
			size_t q2 = q1 == string::npos ? q1 : s.find('?', q1 + 1);
			size_t e = q2 == string::npos ? q2 : s.find("?=", q2 + 1);
			if (e != string::npos && q2 == q1 + 2) {
				string cs = s.substr(i + 2, q1 - i - 2);
				size_t star = cs.find('*');		// (RFC 2231's language)
				if (star != string::npos)
					cs.erase(star);
				char enc = toupper(s[q1 + 1]);
				string text = s.substr(q2 + 1, e - q2 - 1);
				string raw = enc == 'B' ? b64_decode(text) : qp_decode(text, true);
				if (!last_word)
					r += pend_ws;
				pend_ws.clear();
				r += to_utf8(raw, cs);
				last_word = true;
				i = e + 2;
				continue;
			}
		}
		if (s[i] == ' ') {
			pend_ws += ' ';
			i++;
			continue;
		}
		r += pend_ws;
		pend_ws.clear();
		last_word = false;
		size_t j = i;
		while (j < s.size() && s[j] != ' ' && s.compare(j, 2, "=?") != 0)
			j++;
		if (j == i)
			j++;
		r += s.substr(i, j - i);
		i = j;
	}
	r += pend_ws;
	return utf8_fix(trim(r));
}

string header_encode(const string &s)
{
	bool ascii = true;
	for (size_t i = 0; i < s.size(); i++)
		if ((unsigned char)s[i] & 0x80)
			ascii = false;
	if (ascii)
		return s;
	// (in words of 45 bytes at most, whole characters each)
	string r;
	size_t i = 0;
	while (i < s.size()) {
		size_t j = i, last = i;
		while (j < s.size() && j - i < 45) {
			j++;
			while (j < s.size() && ((unsigned char)s[j] & 0xC0) == 0x80)
				j++;
			if (j - i <= 45)
				last = j;
		}
		if (last == i)
			last = j;
		if (!r.empty())
			r += "\r\n ";
		r += "=?UTF-8?B?" + b64_encode(s.substr(i, last - i)) + "?=";
		i = last;
	}
	return r;
}

void Headers::parse(const string &t)
{
	f.clear();
	size_t i = 0;
	while (i < t.size()) {
		size_t e = t.find('\n', i);
		if (e == string::npos)
			e = t.size();
		string line = t.substr(i, e - i);
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);
		i = e + 1;
		if (line.empty())
			break;			// (the headers' end)
		if ((line[0] == ' ' || line[0] == '\t') && !f.empty()) {
			f.back().second += "\n" + line;
			continue;
		}
		size_t c = line.find(':');
		if (c == string::npos)
			continue;
		f.push_back(std::make_pair(lower(trim(line.substr(0, c))), line.substr(c + 1)));
	}
}

string Headers::get(const char *name) const
{
	for (size_t i = 0; i < f.size(); i++)
		if (f[i].first == name)
			return trim(f[i].second);
	return "";
}

string param(const string &v, const char *name)
{
	size_t n = strlen(name), i = 0;
	string lv = lower(v);
	while ((i = lv.find(';', i)) != string::npos) {
		i++;
		while (i < v.size() && isspace((unsigned char)v[i]))
			i++;
		if (lv.compare(i, n, name) == 0) {
			size_t j = i + n;
			while (j < v.size() && isspace((unsigned char)v[j]))
				j++;
			if (j < v.size() && v[j] == '=') {
				j++;
				while (j < v.size() && isspace((unsigned char)v[j]))
					j++;
				if (j < v.size() && v[j] == '"') {
					size_t e = v.find('"', j + 1);
					return v.substr(j + 1, e == string::npos ? string::npos : e - j - 1);
				}
				size_t e = v.find_first_of("; \t\r\n", j);
				return v.substr(j, e == string::npos ? string::npos : e - j);
			}
		}
	}
	return "";
}

// ---- addresses ----

std::vector<Addr> parse_addrs(const string &in)
{
	std::vector<Addr> r;
	string s = header_decode(in), cur;
	int q = 0, ang = 0;
	std::vector<string> parts;
	for (size_t i = 0; i < s.size(); i++) {
		char c = s[i];
		if (c == '"' && (i == 0 || s[i - 1] != '\\'))
			q = !q;
		else if (!q && c == '<')
			ang = 1;
		else if (!q && c == '>')
			ang = 0;
		if (!q && !ang && (c == ',' || c == ';')) {
			parts.push_back(cur);
			cur.clear();
		} else
			cur += c;
	}
	parts.push_back(cur);
	for (size_t k = 0; k < parts.size(); k++) {
		string p = trim(parts[k]);
		if (p.empty())
			continue;
		Addr a;
		size_t lt = p.rfind('<'), gt = p.rfind('>');
		if (lt != string::npos && gt != string::npos && gt > lt) {
			a.mbox = trim(p.substr(lt + 1, gt - lt - 1));
			a.name = trim(p.substr(0, lt));
		} else {
			size_t paren = p.find('(');	// ("a@b (Name)")
			if (paren != string::npos) {
				size_t e = p.find(')', paren);
				a.name = trim(p.substr(paren + 1, e == string::npos ? string::npos : e - paren - 1));
				a.mbox = trim(p.substr(0, paren));
			} else
				a.mbox = p;
		}
		if (a.name.size() >= 2 && a.name[0] == '"' && a.name[a.name.size() - 1] == '"')
			a.name = a.name.substr(1, a.name.size() - 2);
		string nm;
		for (size_t i = 0; i < a.name.size(); i++)
			if (!(a.name[i] == '\\' && i + 1 < a.name.size()))
				nm += a.name[i];
			else
				nm += a.name[++i];
		a.name = trim(nm);
		if (a.mbox.find('@') == string::npos && a.name.empty() && a.mbox.find(':') != string::npos)
			continue;		// ("undisclosed-recipients:")
		if (!a.mbox.empty())
			r.push_back(a);
	}
	return r;
}

string addr_show(const Addr &a)
{
	return a.name.empty() ? a.mbox : a.name;
}

// ---- dates ----

static const char *MON[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
			     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char *DAY[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

static time_t my_timegm(struct tm *t)
{
	static const int cum[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
	long y = t->tm_year + 1900;
	long days = (y - 1970) * 365 + (y - 1969) / 4 - (y - 1901) / 100 + (y - 1601) / 400 +
		    cum[t->tm_mon] + t->tm_mday - 1;
	if (t->tm_mon > 1 && (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)))
		days++;
	return ((days * 24 + t->tm_hour) * 60 + t->tm_min) * 60 + t->tm_sec;
}

time_t imap_date(const char *s)
{
	int d, y, h, m, sec, off = 0;
	char mon[4];
	if (sscanf(s, " %d-%3s-%d %d:%d:%d %d", &d, mon, &y, &h, &m, &sec, &off) < 6)
		return 0;
	struct tm t;
	memset(&t, 0, sizeof t);
	t.tm_mday = d;
	t.tm_year = y - 1900;
	t.tm_hour = h;
	t.tm_min = m;
	t.tm_sec = sec;
	for (int i = 0; i < 12; i++)
		if (!strcasecmp(mon, MON[i]))
			t.tm_mon = i;
	int sign = off < 0 ? -1 : 1;
	off *= sign;
	return my_timegm(&t) - sign * ((off / 100) * 3600 + (off % 100) * 60);
}

string short_date(time_t t)
{
	if (!t)
		return "";
	time_t now = time(NULL);
	struct tm a, b;
	localtime_r(&t, &a);
	localtime_r(&now, &b);
	char r[24];
	if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday)
		snprintf(r, sizeof r, "%d:%02d", a.tm_hour, a.tm_min);
	else if (a.tm_year == b.tm_year || (now - t < 180L * 86400 && t <= now))
		snprintf(r, sizeof r, "%s %d", MON[a.tm_mon], a.tm_mday);
	else
		snprintf(r, sizeof r, "%d/%d/%02d", a.tm_mon + 1, a.tm_mday, a.tm_year % 100);
	return r;
}

string rfc_date(time_t t)
{
	struct tm a;
	localtime_r(&t, &a);
	long off = a.tm_gmtoff / 60;
	char r[48];
	snprintf(r, sizeof r, "%s, %d %s %d %02d:%02d:%02d %c%02ld%02ld", DAY[a.tm_wday], a.tm_mday,
		 MON[a.tm_mon], a.tm_year + 1900, a.tm_hour, a.tm_min, a.tm_sec, off < 0 ? '-' : '+',
		 labs(off) / 60, labs(off) % 60);
	return r;
}

// ---- HTML ----

string html_esc(const string &s)
{
	string r;
	r.reserve(s.size());
	for (size_t i = 0; i < s.size(); i++) {
		switch (s[i]) {
		case '<': r += "&lt;"; break;
		case '>': r += "&gt;"; break;
		case '&': r += "&amp;"; break;
		case '"': r += "&quot;"; break;
		default: r += s[i];
		}
	}
	return r;
}

static size_t find_ci(const string &s, const char *what, size_t from)
{
	size_t n = strlen(what);
	for (size_t i = from; i + n <= s.size(); i++)
		if (!strncasecmp(s.data() + i, what, n))
			return i;
	return string::npos;
}

// (a tag's attributes, without the ones that color or style it)
static string clean_tag(const string &tag)
{
	string r, name;
	size_t i = 1;
	if (i < tag.size() && tag[i] == '/')
		return tag;
	while (i < tag.size() && !isspace((unsigned char)tag[i]) && tag[i] != '>' && tag[i] != '/')
		i++;
	r = tag.substr(0, i);
	name = lower(tag.substr(1, i - 1));
	if (name == "img") {		// (no pictures: their words, if any)
		string alt;
		size_t a = find_ci(tag, "alt=", 0);
		if (a != string::npos) {
			size_t v = a + 4;
			char q = v < tag.size() ? tag[v] : 0;
			if (q == '"' || q == '\'') {
				size_t e = tag.find(q, v + 1);
				alt = tag.substr(v + 1, e == string::npos ? string::npos : e - v - 1);
			}
		}
		alt = trim(alt);
		return alt.empty() ? "" : "[" + alt + "]";
	}
	while (i < tag.size()) {
		while (i < tag.size() && isspace((unsigned char)tag[i]))
			i++;
		if (i >= tag.size() || tag[i] == '>' || tag[i] == '/')
			break;
		size_t a = i;
		while (i < tag.size() && !isspace((unsigned char)tag[i]) && tag[i] != '=' && tag[i] != '>')
			i++;
		string an = lower(tag.substr(a, i - a));
		while (i < tag.size() && isspace((unsigned char)tag[i]))
			i++;
		if (i < tag.size() && tag[i] == '=') {
			i++;
			while (i < tag.size() && isspace((unsigned char)tag[i]))
				i++;
			if (i < tag.size() && (tag[i] == '"' || tag[i] == '\'')) {
				char q = tag[i];
				size_t e = tag.find(q, i + 1);
				i = e == string::npos ? tag.size() : e + 1;
			} else
				while (i < tag.size() && !isspace((unsigned char)tag[i]) && tag[i] != '>')
					i++;
		}
		if (an == "style" || an == "color" || an == "bgcolor" || an == "background" ||
		    an == "text" || an == "link" || an == "vlink" || an == "alink" || an == "class" ||
		    an == "width" || an == "height" || an.compare(0, 2, "on") == 0)
			continue;
		r += " " + tag.substr(a, i - a);
	}
	r += ">";
	return r;
}

string html_clean(const string &h)
{
	string r;
	r.reserve(h.size());
	// (the body's, if it has one)
	size_t start = 0, end = h.size();
	size_t b = find_ci(h, "<body", 0);
	if (b != string::npos) {
		size_t e = h.find('>', b);
		if (e != string::npos)
			start = e + 1;
		size_t be = find_ci(h, "</body", start);
		if (be != string::npos)
			end = be;
	}
	size_t i = start;
	while (i < end) {
		if (h[i] != '<') {
			size_t n = h.find('<', i);
			if (n == string::npos || n > end)
				n = end;
			r.append(h, i, n - i);
			i = n;
			continue;
		}
		if (h.compare(i, 4, "<!--") == 0) {
			size_t e = h.find("-->", i + 4);
			i = e == string::npos ? end : e + 3;
			continue;
		}
		static const char *skip[] = { "style", "script", "head", "title", "xml", 0 };
		bool skipped = false;
		for (int k = 0; skip[k]; k++) {
			size_t n = strlen(skip[k]);
			if (!strncasecmp(h.data() + i + 1, skip[k], n) &&
			    (isspace((unsigned char)h[i + 1 + n]) || h[i + 1 + n] == '>')) {
				string close = string("</") + skip[k];
				size_t e = find_ci(h, close.c_str(), i);
				if (e == string::npos)
					i = end;
				else {
					e = h.find('>', e);
					i = e == string::npos ? end : e + 1;
				}
				skipped = true;
				break;
			}
		}
		if (skipped)
			continue;
		size_t e = h.find('>', i);
		if (e == string::npos || e > end) {
			r += "&lt;";
			i++;
			continue;
		}
		string tag = h.substr(i, e - i + 1);
		string ln = lower(tag.substr(0, 6));
		if (ln.compare(0, 2, "<o") == 0 && tag[2] == ':') {	// (Word's <o:p>)
			i = e + 1;
			continue;
		}
		r += clean_tag(tag);
		i = e + 1;
	}
	return r;
}

string text_to_html(const string &t)
{
	string r = "<p>";
	size_t i = 0;
	while (i < t.size()) {
		if (!t.compare(i, 7, "http://") || !t.compare(i, 8, "https://")) {
			size_t e = i;
			while (e < t.size() && !isspace((unsigned char)t[e]) && t[e] != '<' && t[e] != '>' &&
			       t[e] != '"')
				e++;
			while (e > i && strchr(".,;:)]'!?", t[e - 1]))
				e--;
			string u = t.substr(i, e - i);
			r += "<a href=\"" + html_esc(u) + "\">" + html_esc(u) + "</a>";
			i = e;
			continue;
		}
		char c = t[i];
		if (c == '\r') {
		} else if (c == '\n')
			r += "<br>\n";
		else if (c == ' ' && i + 1 < t.size() && t[i + 1] == ' ')
			r += "&nbsp;";
		else if (c == '\t')
			r += "&nbsp;&nbsp;&nbsp;&nbsp;";
		else if (c == '<')
			r += "&lt;";
		else if (c == '>')
			r += "&gt;";
		else if (c == '&')
			r += "&amp;";
		else
			r += c;
		i++;
	}
	return r + "</p>";
}

void put_entity(string &r, const string &name)
{
	static const struct { const char *n; unsigned c; } E[] = {
		{ "nbsp", ' ' }, { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' },
		{ "apos", '\'' }, { "copy", 0xA9 }, { "reg", 0xAE }, { "hellip", 0x2026 },
		{ "mdash", 0x2014 }, { "ndash", 0x2013 }, { "rsquo", 0x2019 }, { "lsquo", 0x2018 },
		{ "rdquo", 0x201D }, { "ldquo", 0x201C }, { "bull", 0x2022 }, { "middot", 0xB7 },
		{ "zwnj", 0 }, { "zwj", 0 }, { 0, 0 }
	};
	unsigned c = '?';
	if (!name.empty() && name[0] == '#')
		c = name.size() > 1 && (name[1] == 'x' || name[1] == 'X') ? strtoul(name.c_str() + 2, 0, 16)
									 : strtoul(name.c_str() + 1, 0, 10);
	else
		for (int i = 0; E[i].n; i++)
			if (name == E[i].n)
				c = E[i].c;
	if (c == 0xA0)
		c = ' ';
	if (c == 0x200B || c == 0x200C || c == 0x200D || c == 0x34F || c == 0xAD)
		c = 0;
	if (c)
		put_utf8(r, c);
}

string html_to_text(const string &h0)
{
	string h = html_clean(h0), r;
	size_t i = 0;
	bool space = false;
	while (i < h.size()) {
		char c = h[i];
		if (c == '<') {
			size_t e = h.find('>', i);
			if (e == string::npos)
				break;
			string tn = lower(h.substr(i + 1, e - i - 1));
			size_t sp = tn.find_first_of(" \t\r\n/");
			if (sp == 0 && tn[0] == '/')
				sp = tn.find_first_of(" \t\r\n", 1);
			string name = tn.substr(0, sp);
			if (name == "br" || name == "p" || name == "/p" || name == "div" || name == "/div" ||
			    name == "tr" || name == "li" || name == "/h1" || name == "/h2" || name == "/h3" ||
			    name == "h1" || name == "h2" || name == "h3" || name == "/table" || name == "blockquote") {
				if (name == "br" || !r.empty())
					if (name == "br" || r[r.size() - 1] != '\n')
						r += '\n';
				if (name == "p" || name == "/p")
					if (r.size() >= 1 && (r.size() < 2 || r[r.size() - 2] != '\n'))
						r += '\n';
				if (name == "li")
					r += "* ";
				space = false;
			} else if (name == "td" || name == "th")
				if (!r.empty() && r[r.size() - 1] != '\n')
					r += ' ';
			i = e + 1;
			continue;
		}
		if (c == '&') {
			size_t e = h.find(';', i);
			if (e != string::npos && e - i < 10) {
				put_entity(r, h.substr(i + 1, e - i - 1));
				i = e + 1;
				space = false;
				continue;
			}
		}
		if (isspace((unsigned char)c)) {
			if (!space && !r.empty() && r[r.size() - 1] != '\n')
				r += ' ';
			space = true;
		} else {
			r += c;
			space = false;
		}
		i++;
	}
	// (blank lines: two at most)
	string o;
	int nl = 0;
	for (size_t k = 0; k < r.size(); k++) {
		if (r[k] == '\n') {
			while (!o.empty() && o[o.size() - 1] == ' ')
				o.erase(o.size() - 1);
			if (++nl > 2)
				continue;
		} else
			nl = 0;
		o += r[k];
	}
	return trim(o);
}

// ---- modified UTF-7 (RFC 3501's mailbox names) ----

static const char MB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+,";

string mutf7_decode(const string &s)
{
	string r;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] != '&') {
			r += s[i];
			continue;
		}
		size_t e = s.find('-', i);
		if (e == string::npos)
			e = s.size();
		if (e == i + 1) {
			r += '&';
			i = e;
			continue;
		}
		unsigned v = 0, hi = 0;
		int bits = 0;
		for (size_t k = i + 1; k < e; k++) {
			const char *p = strchr(MB64, s[k]);
			if (!p)
				break;
			v = v << 6 | (p - MB64);
			bits += 6;
			if (bits >= 16) {
				bits -= 16;
				unsigned u = v >> bits & 0xFFFF;
				if (u >= 0xD800 && u < 0xDC00)
					hi = u;
				else if (u >= 0xDC00 && u < 0xE000 && hi) {
					put_utf8(r, 0x10000 + ((hi - 0xD800) << 10) + (u - 0xDC00));
					hi = 0;
				} else
					put_utf8(r, u);
			}
		}
		i = e;
	}
	return r;
}

string mutf7_encode(const string &s)
{
	string r;
	size_t i = 0;
	while (i < s.size()) {
		unsigned char c = s[i];
		if (c >= 0x20 && c < 0x7F) {
			r += c == '&' ? "&-" : string(1, c);
			i++;
			continue;
		}
		// (a run of others: UTF-16, base64'd)
		std::vector<unsigned> u;
		while (i < s.size() && !((unsigned char)s[i] >= 0x20 && (unsigned char)s[i] < 0x7F)) {
			unsigned ch = (unsigned char)s[i++];
			int k = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : ch >= 0xC0 ? 1 : 0;
			ch &= k == 3 ? 7 : k == 2 ? 15 : k == 1 ? 31 : 127;
			while (k-- && i < s.size())
				ch = ch << 6 | ((unsigned char)s[i++] & 63);
			if (ch >= 0x10000) {
				ch -= 0x10000;
				u.push_back(0xD800 + (ch >> 10));
				u.push_back(0xDC00 + (ch & 0x3FF));
			} else
				u.push_back(ch);
		}
		r += '&';
		unsigned v = 0;
		int bits = 0;
		for (size_t k = 0; k < u.size(); k++) {
			v = v << 16 | u[k];
			bits += 16;
			while (bits >= 6) {
				bits -= 6;
				r += MB64[v >> bits & 63];
			}
		}
		if (bits)
			r += MB64[v << (6 - bits) & 63];
		r += '-';
	}
	return r;
}

// ---- outgoing ----

bool needs_qp(const string &s)
{
	size_t col = 0;
	for (size_t i = 0; i < s.size(); i++) {
		if ((unsigned char)s[i] & 0x80)
			return true;
		col = s[i] == '\n' ? 0 : col + 1;
		if (col > 76)
			return true;
	}
	return false;
}

string qp_encode(const string &s)
{
	string r;
	size_t col = 0;
	for (size_t i = 0; i < s.size(); i++) {
		unsigned char c = s[i];
		if (c == '\r')
			continue;
		if (c == '\n') {
			// (a line's last space or tab: encoded, or it's lost)
			if (!r.empty() && (r[r.size() - 1] == ' ' || r[r.size() - 1] == '\t')) {
				char sp = r[r.size() - 1];
				r.erase(r.size() - 1);
				r += sp == ' ' ? "=20" : "=09";
			}
			r += "\r\n";
			col = 0;
			continue;
		}
		char e[4];
		bool lit = (c >= 33 && c <= 126 && c != '=') || c == ' ' || c == '\t';
		if (lit) {
			e[0] = c;
			e[1] = 0;
		} else
			snprintf(e, sizeof e, "=%02X", c);
		size_t n = strlen(e);
		if (col + n > 75) {
			r += "=\r\n";
			col = 0;
		}
		r += e;
		col += n;
	}
	return r;
}
