//
// nugui_text.cxx: text in nugui (nugui.h) -- TextView, styled and read
// only (a message), and TextEdit, an editor (a message being written), as
// NugEdit is: its rows laid out again after a change, and only those that
// differ from what's shown drawn again. The text is UTF-8 throughout; the
// desktop's Chicago draws its plain form (to_chicago), a character at a
// time measured.
//
#include "nugui.h"
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

namespace nui {

#define SBW 16
#define CLIP "/tmp/.clipboard"

// a character's bytes at i, and its width as shown (bold: a pixel more)
static int ascii_w[256];
static void widths_init()
{
	static bool done;
	if (done)
		return;
	done = true;
	for (int c = 0; c < 256; c++) {
		char ch = c >= 32 && c < 127 ? c : '?';
		ascii_w[c] = nug_text_w(NUG_SYSTEM, &ch, 1);
	}
}

static int char_len(const string &s, size_t i)
{
	unsigned char c = s[i];
	int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
	if (i + n > s.size())
		n = s.size() - i;
	for (int k = 1; k < n; k++)
		if (((unsigned char)s[i + k] & 0xC0) != 0x80)
			return 1;
	return n;
}

static int char_w(const string &s, size_t i, int *len, bool mono = false, bool bold = false)
{
	int n = char_len(s, i);
	*len = n;
	if (s[i] == '\t')
		return mono ? 6 * 4 : ascii_w[' '] * 4;
	if (mono)
		return 6;
	int w;
	if (n == 1 && (unsigned char)s[i] < 128)
		w = ascii_w[(unsigned char)s[i]];
	else {
		string d = to_chicago(s.substr(i, n));
		w = nug_text_w(NUG_SYSTEM, d.data(), d.size());
	}
	return bold ? w + 1 : w;
}

static void clip_write(const string &s)
{
	int fd = open(CLIP, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		(void)!write(fd, s.data(), s.size());
		close(fd);
	}
}

static string clip_read()
{
	string s;
	int fd = open(CLIP, O_RDONLY);
	if (fd < 0)
		return s;
	char b[4096];
	int n;
	while ((n = read(fd, b, sizeof b)) > 0 && s.size() < 1 << 20)
		s.append(b, n);
	close(fd);
	return s;
}

// ---- TextView ----

TextView::TextView(Window *w, int x, int y, int ww, int hh)
	: Widget(w, x, y, ww, hh), top(0), laid_w(-1)
{
	sb = new Scroll(w, x + ww - SBW, y, SBW, hh);
	sb->on_change = [this] { scroll_to(sb->value); };
}

TextView::~TextView() { if (win) delete sb; }

void TextView::set_plain(const string &t)
{
	vector<Para> ps;
	size_t i = 0;
	while (i <= t.size()) {
		size_t e = t.find('\n', i);
		Para p;
		Span s;
		s.text = t.substr(i, e == string::npos ? string::npos : e - i);
		s.style = 0;
		if (!s.text.empty() && s.text[0] == '>')
			s.style = S_QUOTE;
		p.spans.push_back(s);
		ps.push_back(p);
		if (e == string::npos)
			break;
		i = e + 1;
	}
	set(ps);
}

void TextView::set(const vector<Para> &p)
{
	paras = p;
	laid_w = -1;
	top = 0;
	layout();
	redraw();
}

void TextView::moved()
{
	sb->r = Rect(r.x1() - SBW, r.y, SBW, r.h);
	laid_w = -1;
	layout();
}

int TextView::lines_in(int from, int h) const
{
	int k = 0;
	for (int i = from; i < (int)lines.size(); i++) {
		if (line_y[i] + lines[i].h - line_y[from] > h)
			break;
		k++;
	}
	return k < 1 ? 1 : k;
}

void TextView::layout()
{
	widths_init();
	int width = r.w - SBW - 12;
	if (width == laid_w)
		return;
	laid_w = width;
	lines.clear();
	links.clear();
	line_y.clear();
	int lh = font_h() + 1, y = 0;
	for (size_t pi = 0; pi < paras.size(); pi++) {
		const Para &p = paras[pi];
		y += p.space;
		if (p.rule) {
			Line l;
			l.h = lh / 2 + 1;
			l.rule = true;
			l.quote = 0;
			line_y.push_back(y);
			lines.push_back(l);
			y += l.h;
			continue;
		}
		int quote = p.quote;
		for (size_t k = 0; k < p.spans.size(); k++)
			if ((p.spans[k].style & S_QUOTE) && !quote)
				quote = 1;
		if (quote > 6)
			quote = 6;
		int x0 = p.indent + quote * 10, x = x0, room = width - x0;
		if (room < 40)
			room = 40;
		Line cur;
		cur.h = lh;
		cur.rule = false;
		cur.quote = quote;
		auto flush = [&]() {
			line_y.push_back(y);
			lines.push_back(cur);
			y += cur.h;
			cur.pieces.clear();
			x = x0;
		};
		for (size_t k = 0; k < p.spans.size(); k++) {
			const Span &sp = p.spans[k];
			int link = -1;
			if (sp.style & S_LINK) {
				link = links.size();
				links.push_back(sp.link);
			}
			bool mono = sp.style & S_MONO, bold = sp.style & S_BOLD;
			// (a word at a time: its spaces after it kept with it)
			size_t i = 0;
			const string &t = sp.text;
			while (i < t.size()) {
				size_t e = i;
				while (e < t.size() && t[e] != ' ')
					e++;
				while (e < t.size() && t[e] == ' ')
					e++;
				string word = t.substr(i, e - i);
				int ww = 0, len;
				for (size_t j = 0; j < word.size(); j += len)
					ww += char_w(word, j, &len, mono, bold);
				size_t tr = word.find_last_not_of(' ');
				int wtrim = 0;
				string trimmed = tr == string::npos ? string() : word.substr(0, tr + 1);
				for (size_t j = 0; j < trimmed.size(); j += len)
					wtrim += char_w(trimmed, j, &len, mono, bold);
				if (x > x0 && x + wtrim > x0 + room)
					flush();
				// (a word wider than the line: cut where it fits)
				while (x == x0 && wtrim > room && word.size() > 1) {
					size_t j = 0;
					int w2 = 0;
					while (j < word.size()) {
						int cw = char_w(word, j, &len, mono, bold);
						if (w2 + cw > room && j > 0)
							break;
						w2 += cw;
						j += len;
					}
					cur.pieces.push_back(Piece{ x, word.substr(0, j), sp.style, link });
					flush();
					word = word.substr(j);
					wtrim = 0;
					for (size_t q = 0; q < word.size(); q += len)
						wtrim += char_w(word, q, &len, mono, bold);
					ww = wtrim;
				}
				if (!word.empty()) {
					cur.pieces.push_back(Piece{ x, word, sp.style, link });
					x += ww;
				}
				i = e;
			}
		}
		flush();
	}
	int shown = lines.empty() ? 1 : lines_in(0, r.h - 4);
	int mt = (int)lines.size() - shown;
	if (mt < 0)
		mt = 0;
	if (top > mt)
		top = mt;
	sb->set(top, mt, shown > 1 ? shown - 1 : 1);
}

int TextView::line_at(int y) const
{
	if (lines.empty())
		return -1;
	int base = line_y[top] - (r.y + 2);
	for (int i = top; i < (int)lines.size(); i++)
		if (y < line_y[i] - base + lines[i].h)
			return i;
	return -1;
}

void TextView::scroll_to(int t)
{
	int shown = lines.empty() ? 1 : lines_in(0, r.h - 4);
	int mt = (int)lines.size() - shown;
	if (mt < 0) mt = 0;
	if (t > mt) t = mt;
	if (t < 0) t = 0;
	if (t == top)
		return;
	int dy = line_y.empty() ? 0 : line_y[t] - line_y[top];
	top = t;
	sb->set(top, mt, shown > 1 ? shown - 1 : 1);
	int ih = r.h - 4;
	if (dy > -ih && dy < ih && win) {
		win->paint();
		int x0 = r.x + 1, x1 = r.x1() - SBW, y0 = r.y + 2, y1 = r.y + 2 + ih;
		nug_scroll(win->id, x0, y0, x1, y1, 0, -dy);
		if (dy > 0)
			redraw(Rect(x0, y1 - dy - lines[top].h, x1 - x0, dy + lines[top].h));
		else
			redraw(Rect(x0, y0, x1 - x0, -dy + font_h()));
	} else
		redraw();
}

void TextView::draw(const Rect &part)
{
	layout();
	frame(r.x, r.y, r.x1() - SBW + 1, r.y1());
	fill(r.x + 1, r.y + 1, r.x1() - SBW, r.y1() - 1, NUG_WHITE);
	if (lines.empty())
		return;
	int base = line_y[top] - (r.y + 2), bottom = r.y1() - 2;
	for (int i = top; i < (int)lines.size(); i++) {
		int ly = line_y[i] - base;
		const Line &l = lines[i];
		if (ly + l.h > bottom)
			break;
		if (ly + l.h <= part.y || ly >= part.y1())
			continue;
		if (l.rule) {
			fill(r.x + 6, ly + l.h / 2, r.x1() - SBW - 6, ly + l.h / 2 + 1, NUG_BLACK);
			continue;
		}
		for (int q = 0; q < l.quote; q++)
			fill(r.x + 6 + q * 10, ly, r.x + 8 + q * 10, ly + l.h, NUG_GRAY);
		for (size_t k = 0; k < l.pieces.size(); k++) {
			const Piece &p = l.pieces[k];
			int px = r.x + 6 + p.x;
			if (p.style & S_MONO) {
				string d = to_chicago(p.text);
				if (!d.empty())
					nug_text(win->id, px, ly + 1, NUG_MONO, NUG_TEXT_BLACK, d.data(), d.size() > 180 ? 180 : d.size());
			} else
				text(px, ly, p.text, NUG_TEXT_BLACK, p.style & S_BOLD);
			if (p.style & S_LINK) {	// (underlined: its words, not the space after)
				string t = p.text;
				while (!t.empty() && t[t.size() - 1] == ' ')
					t.erase(t.size() - 1);
				int w = text_w(t, p.style & S_BOLD);
				fill(px, ly + font_asc() + 2, px + w, ly + font_asc() + 3, NUG_BLACK);
			}
		}
	}
}

bool TextView::down(int x, int y, int)
{
	take_focus();
	int i = line_at(y);
	if (i < 0)
		return true;
	for (size_t k = 0; k < lines[i].pieces.size(); k++) {
		const Piece &p = lines[i].pieces[k];
		int px = r.x + 6 + p.x, w = text_w(p.text, p.style & S_BOLD);
		if (p.link >= 0 && x >= px && x < px + w) {
			if (on_link)
				on_link(links[p.link]);
			return true;
		}
	}
	return true;
}

bool TextView::key(const KeyEv &k)
{
	int c = k.key == K_CHAR ? k.c : 0;
	int page = lines.empty() ? 1 : lines_in(top, r.h - 4);
	if (k.key == K_UP || c == 'w' || c == 'W') { scroll_to(top - 1); return true; }
	if (k.key == K_DOWN || c == 's' || c == 'S') { scroll_to(top + 1); return true; }
	if (k.key == K_PGUP) { scroll_to(top - page + 1); return true; }
	if (k.key == K_PGDN || c == ' ') { scroll_to(top + page - 1); return true; }
	if (k.key == K_HOME) { scroll_to(0); return true; }
	if (k.key == K_END) { scroll_to(lines.size()); return true; }
	return false;
}

// ---- TextEdit ----

TextEdit::TextEdit(Window *w, int x, int y, int ww, int hh)
	: Widget(w, x, y, ww, hh), caret(0), anchor(0), top(0), goal_x(-1), laid_w(-1), merging(false),
	  clicks_(0), word_a(0), word_b(0)
{
	sb = new Scroll(w, x + ww - SBW, y, SBW, hh);
	sb->on_change = [this] { scroll_to(sb->value); };
	starts.push_back(0);
}

TextEdit::~TextEdit() { if (win) delete sb; }

void TextEdit::select(int a, int b)
{
	int n = text.size();
	anchor = a < 0 ? 0 : a > n ? n : a;
	caret = b < 0 ? 0 : b > n ? n : b;
	goal_x = -1;
	make_visible();
	refresh();
}

void TextEdit::show_top(int pos)
{
	int n = text.size();
	scroll_to(row_of(pos < 0 ? 0 : pos > n ? n : pos));
}

void TextEdit::replace_range(int a, int b, const string &with)
{
	int n = text.size();
	a = a < 0 ? 0 : a > n ? n : a;
	b = b < a ? a : b > n ? n : b;
	replace(a, b, with);	// (on_change told)
}

int TextEdit::rows_shown() const { int k = (r.h - 4) / (font_h() + 1); return k < 1 ? 1 : k; }

void TextEdit::set(const string &t)
{
	text = t;
	caret = anchor = 0;
	top = 0;
	undo_.clear();
	laid_w = -1;
	relayout();
	shown_.clear();
	redraw();
}

void TextEdit::moved()
{
	sb->r = Rect(r.x1() - SBW, r.y, SBW, r.h);
	laid_w = -1;
	relayout();
	shown_.clear();
}

int TextEdit::prev_char(int p) const
{
	if (p <= 0)
		return 0;
	p--;
	while (p > 0 && ((unsigned char)text[p] & 0xC0) == 0x80)
		p--;
	return p;
}

int TextEdit::next_char(int p) const
{
	if (p >= (int)text.size())
		return text.size();
	return p + char_len(text, p);
}

// the rows: each to the width, broken after a space (a word too long for
// one: where it fits), and at each newline
void TextEdit::relayout()
{
	widths_init();
	int width = r.w - SBW - 10;
	laid_w = width;
	starts.clear();
	starts.push_back(0);
	int x = 0, brk = -1, i = 0, n = text.size(), len;
	while (i < n) {
		if (text[i] == '\n') {
			starts.push_back(i + 1);
			x = 0;
			brk = -1;
			i++;
			continue;
		}
		int cw = char_w(text, i, &len);
		if (x + cw > width && text[i] != ' ') {
			int at = brk > starts.back() ? brk : i;
			if (at <= starts.back())
				at = i;
			starts.push_back(at);
			x = 0;
			brk = -1;
			i = at;
			continue;
		}
		x += cw;
		i += len;
		if (text[i - 1] == ' ')
			brk = i;
	}
	int mt = (int)starts.size() - rows_shown();
	if (mt < 0) mt = 0;
	if (top > mt) top = mt;
	sb->set(top, mt, rows_shown() - 1);
}

int TextEdit::row_of(int pos) const
{
	int lo = 0, hi = starts.size() - 1;
	while (lo < hi) {
		int mid = (lo + hi + 1) / 2;
		if (starts[mid] <= pos)
			lo = mid;
		else
			hi = mid - 1;
	}
	// (a caret just after a row broken at a space, not a newline: the next row's start)
	return lo;
}

static int row_end(const vector<int> &starts, const string &t, int row)
{
	int e = row + 1 < (int)starts.size() ? starts[row + 1] : t.size();
	if (e > starts[row] && e - 1 < (int)t.size() && t[e - 1] == '\n')
		e--;
	return e;
}

int TextEdit::x_of(int row, int pos) const
{
	int x = 0, len;
	for (int i = starts[row]; i < pos && i < (int)text.size(); i += len)
		x += char_w(text, i, &len);
	return x;
}

int TextEdit::pos_at(int row, int x) const
{
	if (row < 0)
		return 0;
	if (row >= (int)starts.size())
		return text.size();
	int e = row_end(starts, text, row), px = 0, len;
	for (int i = starts[row]; i < e; i += len) {
		int cw = char_w(text, i, &len);
		if (x < px + cw / 2)
			return i;
		px += cw;
	}
	// (past a row broken at a space: before it, not on the next row)
	if (row + 1 < (int)starts.size() && e == starts[row + 1] && e > starts[row])
		return prev_char(e);
	return e;
}

void TextEdit::make_visible()
{
	int row = row_of(caret), rs = rows_shown();
	if (row < top)
		scroll_to(row);
	else if (row >= top + rs)
		scroll_to(row - rs + 1);
}

void TextEdit::scroll_to(int t)
{
	int mt = (int)starts.size() - rows_shown();
	if (mt < 0) mt = 0;
	if (t > mt) t = mt;
	if (t < 0) t = 0;
	if (t == top)
		return;
	int d = t - top, rs = rows_shown(), rh = font_h() + 1;
	top = t;
	sb->set(top, mt, rs - 1);
	if (d > -rs && d < rs && win && (int)shown_.size() == rs) {
		win->paint();
		int x0 = r.x + 1, x1 = r.x1() - SBW, y0 = r.y + 2, y1 = r.y + 2 + rs * rh;
		nug_scroll(win->id, x0, y0, x1, y1, 0, -d * rh);
		// (what's shown moved with it; the rows that came in, unknown)
		if (d > 0) {
			shown_.erase(shown_.begin(), shown_.begin() + d);
			shown_.resize(rs);
			for (int k = rs - d; k < rs; k++)
				shown_[k].valid = false;
		} else {
			shown_.insert(shown_.begin(), -d, Shown());
			shown_.resize(rs);
			for (int k = 0; k < -d; k++)
				shown_[k].valid = false;
		}
	} else
		shown_.clear();
	refresh();
}

// what's shown made what it is: each row compared, and drawn if it differs
void TextEdit::refresh()
{
	int rs = rows_shown(), rh = font_h() + 1;
	if ((int)shown_.size() != rs) {
		shown_.assign(rs, Shown());
		for (int k = 0; k < rs; k++)
			shown_[k].valid = false;
	}
	int a, b;
	sel(a, b);
	bool foc = has_focus() && enabled;
	for (int k = 0; k < rs; k++) {
		int row = top + k;
		Shown now;
		now.valid = true;
		now.s0 = now.s1 = -1;
		now.caret_on = false;
		now.cx = 0;
		if (row < (int)starts.size()) {
			int s = starts[row], e = row_end(starts, text, row);
			now.t = text.substr(s, e - s);
			if (a != b && foc && b > s && a <= e) {
				now.s0 = x_of(row, a > s ? a : s);
				now.s1 = b > e ? x_of(row, e) + (row + 1 < (int)starts.size() ? 4 : 0) : x_of(row, b);
			}
			if (a == b && foc && row == row_of(caret)) {
				now.caret_on = true;
				now.cx = x_of(row, caret);
			}
		}
		Shown &was = shown_[k];
		if (was.valid && was.t == now.t && was.s0 == now.s0 && was.s1 == now.s1 &&
		    was.caret_on == now.caret_on && (!now.caret_on || was.cx == now.cx))
			continue;
		was = now;
		redraw(Rect(r.x + 1, r.y + 2 + k * rh, r.w - SBW - 1, rh));
	}
}

void TextEdit::draw(const Rect &part)
{
	if (laid_w != r.w - SBW - 10)
		relayout();
	frame(r.x, r.y, r.x1() - SBW + 1, r.y1());
	int rs = rows_shown(), rh = font_h() + 1, x0 = r.x + 5;
	int a, b;
	sel(a, b);
	bool foc = has_focus() && enabled;
	for (int k = 0; k < rs; k++) {
		int row = top + k, ry = r.y + 2 + k * rh;
		if (ry + rh <= part.y || ry >= part.y1())
			continue;
		fill(r.x + 1, ry, r.x1() - SBW, ry + rh, NUG_WHITE);
		if (row >= (int)starts.size())
			continue;
		int s = starts[row], e = row_end(starts, text, row);
		// (drawn a run of plain characters at a time: tabs as spaces)
		string t;
		for (int q = s; q < e; q++)		// (tabs as four spaces, as they're measured)
			if (text[q] == '\t')
				t += "    ";
			else
				t += text[q];
		Widget::text(x0, ry, t);
		if (a != b && foc && b > s && a <= e) {
			int sx0 = x_of(row, a > s ? a : s), sx1 = b > e ? x_of(row, e) + (row + 1 < (int)starts.size() ? 4 : 0) : x_of(row, b);
			fill(x0 + sx0, ry, x0 + sx1, ry + rh, NUG_INVERT);
		} else if (a == b && foc && row == row_of(caret)) {
			int cx = x0 + x_of(row, caret);
			fill(cx - 1, ry, cx, ry + rh, NUG_BLACK);
		}
	}
	int yb = r.y + 2 + rs * rh;
	if (yb < r.y1() - 1)
		fill(r.x + 1, yb, r.x1() - SBW, r.y1() - 1, NUG_WHITE);
	fill(r.x + 1, r.y + 1, r.x1() - SBW, r.y + 2, NUG_WHITE);
	if (!enabled)
		fill(r.x + 1, r.y + 1, r.x1() - SBW, r.y1() - 1, NUG_DIM);
	// (what's drawn, as what's shown)
	if ((int)shown_.size() != rs) {
		shown_.assign(rs, Shown());
		for (int k = 0; k < rs; k++)
			shown_[k].valid = false;
	}
}

void TextEdit::focused(bool) { refresh(); }

void TextEdit::replace(int a, int b, const string &with, bool typing)
{
	Undo u;
	u.at = a;
	u.was = text.substr(a, b - a);
	u.now = with;
	u.caret = caret;
	if (typing && merging && !undo_.empty() && undo_.back().at + (int)undo_.back().now.size() == a && a == b &&
	    with != "\n") {
		undo_.back().now += with;
	} else {
		undo_.push_back(u);
		if (undo_.size() > 200)
			undo_.erase(undo_.begin());
	}
	merging = typing;
	text.replace(a, b - a, with);
	caret = anchor = a + with.size();
	relayout();
	make_visible();
	refresh();
	if (on_change)
		on_change();
}

void TextEdit::undo()
{
	if (undo_.empty())
		return;
	Undo u = undo_.back();
	undo_.pop_back();
	text.replace(u.at, u.now.size(), u.was);
	caret = anchor = u.at + u.was.size();
	merging = false;
	relayout();
	make_visible();
	refresh();
	if (on_change)
		on_change();
}

void TextEdit::move_to(int pos, bool extend)
{
	if (pos < 0) pos = 0;
	if (pos > (int)text.size()) pos = text.size();
	caret = pos;
	if (!extend)
		anchor = pos;
	merging = false;
	make_visible();
	refresh();
}

bool TextEdit::down(int x, int y, int clicks)
{
	if (!enabled)
		return false;
	take_focus();
	int row = top + (y - r.y - 2) / (font_h() + 1);
	if (row >= (int)starts.size())
		row = starts.size() - 1;
	int p = pos_at(row, x - (r.x + 5));
	clicks_ = clicks;
	goal_x = -1;
	if (clicks >= 3) {		// (the whole paragraph)
		int s = text.rfind('\n', p > 0 ? p - 1 : 0);
		s = p == 0 || s == (int)string::npos ? 0 : s + 1;
		size_t e = text.find('\n', p);
		anchor = s;
		caret = e == string::npos ? text.size() : e;
		word_a = anchor;
		word_b = caret;
	} else if (clicks == 2) {	// (a word)
		auto in_word = [&](int i) { unsigned char c = text[i]; return c >= 0x80 || isalnum(c) || c == '\'' || c == '_'; };
		int s = p, e = p;
		while (s > 0 && in_word(prev_char(s)))
			s = prev_char(s);
		while (e < (int)text.size() && in_word(e))
			e = next_char(e);
		anchor = s;
		caret = e;
		word_a = s;
		word_b = e;
	} else if (nug_mods() & NUG_MOD_SHIFT)
		caret = p;
	else
		caret = anchor = p;
	merging = false;
	refresh();
	return true;
}

void TextEdit::drag(int x, int y)
{
	int rh = font_h() + 1, row = top + (y - r.y - 2) / rh;
	if (y < r.y + 2) {
		scroll_to(top - 1);
		row = top;
	} else if (y >= r.y + 2 + rows_shown() * rh) {
		scroll_to(top + 1);
		row = top + rows_shown() - 1;
	}
	if (row < 0) row = 0;
	if (row >= (int)starts.size()) row = starts.size() - 1;
	int p = pos_at(row, x - (r.x + 5));
	if (clicks_ >= 2) {		// (by words, from the one clicked)
		if (p < word_a) {
			anchor = word_b;
			caret = p;
		} else {
			anchor = word_a;
			caret = p > word_b ? p : word_b;
		}
	} else
		caret = p;
	refresh();
}

bool TextEdit::key(const KeyEv &k)
{
	bool shift = k.mods & NUG_MOD_SHIFT, cmd = k.mods & NUG_MOD_CMD;
	int a, b;
	sel(a, b);
	switch (k.key) {
	case K_CHAR:
		replace(a, b, string(k.raw, k.n), true);
		goal_x = -1;
		return true;
	case K_RETURN:
		replace(a, b, "\n", true);
		goal_x = -1;
		return true;
	case K_BACKSPACE:
		if (a != b)
			replace(a, b, "");
		else if (a > 0)
			replace(prev_char(a), a, "");
		goal_x = -1;
		return true;
	case K_DELETE:
		if (a != b)
			replace(a, b, "");
		else if (a < (int)text.size())
			replace(a, next_char(a), "");
		goal_x = -1;
		return true;
	case K_LEFT:
		goal_x = -1;
		if (!shift && a != b)
			move_to(a, false);
		else if (cmd)
			move_to(starts[row_of(caret)], shift);
		else
			move_to(prev_char(caret), shift);
		return true;
	case K_RIGHT:
		goal_x = -1;
		if (!shift && a != b)
			move_to(b, false);
		else if (cmd)
			move_to(row_end(starts, text, row_of(caret)), shift);
		else
			move_to(next_char(caret), shift);
		return true;
	case K_UP:
	case K_DOWN:
	case K_PGUP:
	case K_PGDN: {
		int row = row_of(caret);
		if (goal_x < 0)
			goal_x = x_of(row, caret);
		int d = k.key == K_UP ? -1 : k.key == K_DOWN ? 1 : k.key == K_PGUP ? -rows_shown() + 1 : rows_shown() - 1;
		if (cmd)
			d = k.key == K_UP || k.key == K_PGUP ? -(int)starts.size() : (int)starts.size();
		int nr = row + d;
		if (nr < 0) {
			move_to(0, shift);
			return true;
		}
		if (nr >= (int)starts.size()) {
			move_to(text.size(), shift);
			return true;
		}
		int keep = goal_x;
		move_to(pos_at(nr, goal_x), shift);
		goal_x = keep;
		return true;
	}
	case K_HOME:
		move_to(0, shift);
		return true;
	case K_END:
		move_to(text.size(), shift);
		return true;
	case K_CMD:
		if (k.c == 'Z') { undo(); return true; }
		if (k.c == 'A') { anchor = 0; caret = text.size(); refresh(); return true; }
		return false;
	default:
		return false;
	}
}

bool TextEdit::edit(int id)
{
	int a, b;
	sel(a, b);
	switch (id) {
	case NUG_MUNDO: undo(); return true;
	case NUG_MCOPY: if (a != b) clip_write(text.substr(a, b - a)); return true;
	case NUG_MCUT: if (a != b) { clip_write(text.substr(a, b - a)); replace(a, b, ""); } return true;
	case NUG_MPASTE: { string c = clip_read(); if (!c.empty()) replace(a, b, c); return true; }
	case NUG_MCLEAR: if (a != b) replace(a, b, ""); return true;
	case NUG_MSELALL: anchor = 0; caret = text.size(); refresh(); return true;
	}
	return false;
}

bool TextEdit::can_edit(int id) const
{
	int a, b;
	sel(a, b);
	switch (id) {
	case NUG_MUNDO: return !undo_.empty();
	case NUG_MCUT: case NUG_MCOPY: case NUG_MCLEAR: return a != b;
	case NUG_MPASTE: return access(CLIP, R_OK) == 0;
	case NUG_MSELALL: return !text.empty();
	}
	return false;
}

}  // namespace nui
