// rich.cxx: a message's HTML or text as nugui's paragraphs (rich.h)
#include "rich.h"
#include "mime.h"
#include <string.h>
#include <strings.h>
#include <ctype.h>

using std::string;
using std::vector;
using nui::Para;
using nui::Span;

// a run of text's links made links: http://, https://, www.
static void add_linked(Para &p, const string &t, int style)
{
	size_t i = 0, from = 0;
	auto plain = [&](size_t a, size_t b) {
		if (b > a)
			p.spans.push_back(Span{ t.substr(a, b - a), style, "" });
	};
	while (i < t.size()) {
		bool at = !t.compare(i, 7, "http://") || !t.compare(i, 8, "https://") ||
			  (!t.compare(i, 4, "www.") && (i == 0 || isspace((unsigned char)t[i - 1]) || t[i - 1] == '('));
		if (!at) {
			i++;
			continue;
		}
		size_t e = i;
		while (e < t.size() && !isspace((unsigned char)t[e]) && t[e] != '<' && t[e] != '>' && t[e] != '"')
			e++;
		while (e > i && strchr(".,;:)]'!?", t[e - 1]))
			e--;
		if (e - i < 8) {
			i = e + 1;
			continue;
		}
		plain(from, i);
		string u = t.substr(i, e - i);
		p.spans.push_back(Span{ u, style | nui::S_LINK, u.compare(0, 4, "www.") ? u : "http://" + u });
		i = from = e;
	}
	plain(from, t.size());
}

void text_paras(const string &t, vector<Para> &out)
{
	size_t i = 0;
	while (i <= t.size()) {
		size_t e = t.find('\n', i);
		if (e == string::npos)
			e = t.size();
		string line = t.substr(i, e - i);
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);
		Para p;
		// (its quoting: "> > " or ">>" as bars, the marks off)
		size_t k = 0;
		while (k < line.size() && line[k] == '>') {
			p.quote++;
			k++;
			if (k < line.size() && line[k] == ' ')
				k++;
		}
		line = line.substr(k);
		for (size_t j = 0; j < line.size(); j++)
			if (line[j] == '\t')
				line.replace(j, 1, "    ");
		add_linked(p, line, 0);
		out.push_back(p);
		if (e >= t.size())
			break;
		i = e + 1;
	}
	while (!out.empty() && out.back().spans.empty() && !out.back().quote)
		out.pop_back();
}

// ---- HTML ----

namespace {

struct Html {
	vector<Para> &out;
	Para cur;
	string word;		// (text not yet put in a span)
	int bold, mono, pre, quote, list, link_n;
	string link;
	bool space;		// (a space owed before the next word)
	int gap;		// (the space owed above the next paragraph)
	bool any;		// (the paragraph has words)
	vector<int> olnum;	// (each list's: -1 a bullet list, else the next number)
	explicit Html(vector<Para> &o) : out(o), bold(0), mono(0), pre(0), quote(0), list(0), link_n(0),
		space(false), gap(0), any(false) {}

	int style() const
	{
		return (bold ? nui::S_BOLD : 0) | (mono || pre ? nui::S_MONO : 0) | (!link.empty() ? nui::S_LINK : 0);
	}
	void put()		// (the words so far, as a span in the style now)
	{
		if (space && (any || !word.empty())) {	// (a space owed: before the style changes)
			word += ' ';
			space = false;
		}
		if (word.empty())
			return;
		if (link.empty() && !pre)
			add_linked(cur, word, style());
		else
			cur.spans.push_back(Span{ word, style(), link });
		word.clear();
		any = true;
	}
	void text(const string &s)	// (decoded UTF-8)
	{
		for (size_t i = 0; i < s.size(); i++) {
			char c = s[i];
			if (pre) {
				if (c == '\r')
					continue;
				if (c == '\n') {
					brk(false);
					continue;
				}
				if (c == '\t') {
					word += "    ";
					continue;
				}
				word += c;
				continue;
			}
			if (isspace((unsigned char)c)) {
				if (any || !word.empty())
					space = true;
				continue;
			}
			if (space) {
				word += ' ';
				space = false;
			}
			word += c;
		}
	}
	void start_para()
	{
		cur = Para();
		cur.quote = quote;
		cur.indent = list * 16;
		cur.space = out.empty() ? 0 : gap;
		gap = 0;
		any = false;
		space = false;
	}
	// a line's end: the paragraph out (an empty one too, if forced: <br><br>)
	void brk(bool block)
	{
		put();
		if (any || !block) {
			if (!any)
				cur.spans.clear();
			out.push_back(cur);
		}
		start_para();
	}
	void block(int above)	// (a block's edge: a paragraph ends, space owed)
	{
		put();
		if (any)
			out.push_back(cur);
		int g = gap > above ? gap : above;
		start_para();
		gap = out.empty() ? 0 : g;
	}
};

string attr(const string &tag, const char *name)
{
	size_t n = strlen(name);
	for (size_t i = 0; i + n < tag.size(); i++) {
		if (strncasecmp(tag.c_str() + i, name, n) || tag[i + n] != '=' || !isspace((unsigned char)tag[i - 1]))
			continue;
		size_t v = i + n + 1;
		if (v < tag.size() && (tag[v] == '"' || tag[v] == '\'')) {
			size_t e = tag.find(tag[v], v + 1);
			return tag.substr(v + 1, e == string::npos ? string::npos : e - v - 1);
		}
		size_t e = v;
		while (e < tag.size() && !isspace((unsigned char)tag[e]) && tag[e] != '>')
			e++;
		return tag.substr(v, e - v);
	}
	return "";
}

string decode(const string &s)
{
	string r;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '&') {
			size_t e = s.find(';', i);
			if (e != string::npos && e - i < 10) {
				put_entity(r, s.substr(i + 1, e - i - 1));
				i = e;
				continue;
			}
		}
		r += s[i];
	}
	return r;
}

}  // namespace

void html_paras(const string &html, vector<Para> &out)
{
	string h = html_clean(html);
	Html m(out);
	m.start_para();
	size_t i = 0;
	while (i < h.size()) {
		if (h[i] != '<') {
			size_t e = h.find('<', i);
			if (e == string::npos)
				e = h.size();
			m.text(decode(h.substr(i, e - i)));
			i = e;
			continue;
		}
		size_t e = h.find('>', i);
		if (e == string::npos)
			break;
		string tag = h.substr(i, e - i + 1);
		i = e + 1;
		bool close = tag.size() > 1 && tag[1] == '/';
		size_t a = close ? 2 : 1, b = a;
		while (b < tag.size() && (isalnum((unsigned char)tag[b])))
			b++;
		string n = lower(tag.substr(a, b - a));
		if (n == "br") {
			m.brk(false);
		} else if (n == "p" || n == "div" || n == "table" || n == "center" || n == "dl" || n == "dd" ||
			   n == "dt" || n == "address" || n == "section" || n == "article" || n == "header" ||
			   n == "footer" || n == "form") {
			m.block(n == "p" ? 6 : 0);
		} else if (n == "tr") {
			m.block(0);
		} else if (n == "td" || n == "th") {
			if (!close && (m.any || !m.word.empty()))
				m.space = true;
		} else if (n.size() == 2 && n[0] == 'h' && n[1] >= '1' && n[1] <= '6') {
			m.block(8);
			m.bold += close ? -1 : 1;
			if (m.bold < 0)
				m.bold = 0;
		} else if (n == "b" || n == "strong") {
			m.put();
			m.bold += close ? -1 : 1;
			if (m.bold < 0)
				m.bold = 0;
		} else if (n == "code" || n == "tt" || n == "kbd" || n == "samp") {
			m.put();
			m.mono += close ? -1 : 1;
			if (m.mono < 0)
				m.mono = 0;
		} else if (n == "pre") {
			m.block(6);
			m.pre += close ? -1 : 1;
			if (m.pre < 0)
				m.pre = 0;
		} else if (n == "blockquote") {
			m.block(4);
			m.quote += close ? -1 : 1;
			if (m.quote < 0)
				m.quote = 0;
			m.cur.quote = m.quote;
		} else if (n == "ul" || n == "ol") {
			m.block(m.list ? 0 : 4);
			if (close) {
				if (m.list)
					m.list--;
				if (!m.olnum.empty())
					m.olnum.pop_back();
			} else {
				m.list++;
				m.olnum.push_back(n == "ol" ? 1 : -1);
			}
			m.cur.indent = m.list * 16;
		} else if (n == "li" && !close) {
			m.block(0);
			int none = -1;
			int &k = m.olnum.empty() ? none : m.olnum.back();
			if (k < 0)
				m.word = "\xe2\x80\xa2 ";
			else
				m.word = std::to_string(k++) + ". ";
			m.any = true;
		} else if (n == "hr") {
			m.block(4);
			Para r;
			r.rule = true;
			r.space = 2;
			out.push_back(r);
			m.start_para();
			m.gap = 2;
		} else if (n == "a") {
			m.put();
			if (close)
				m.link.clear();
			else {
				string href = decode(attr(tag, "href"));
				if (!href.empty() && strncasecmp(href.c_str(), "javascript:", 11))
					m.link = href;
			}
		}
	}
	m.block(0);
	while (!out.empty() && out.back().spans.empty() && !out.back().rule)
		out.pop_back();
}
