//
// nugui.cxx: windows of controls on the SDK (nugui.h) -- drawn as nugdesk.c
// draws its own: rrect's corners, rbutton's ring, the Alert and Zone
// pop-ups, draw_vsb's arrows, gray track and white thumb.
//
// The SDK's clip cuts fills, but text (and frames) only when they're wholly
// outside: so widgets cut their words to fit themselves (text_in), and draw
// a whole row at a time.
//
#include "nugui.h"
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#include <algorithm>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/select.h>

namespace nui {

long long now_ms()
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

Rect Rect::cut(const Rect &o) const
{
	int a = x > o.x ? x : o.x, b = y > o.y ? y : o.y;
	int c = x1() < o.x1() ? x1() : o.x1(), d = y1() < o.y1() ? y1() : o.y1();
	return c > a && d > b ? Rect(a, b, c - a, d - b) : Rect();
}

Rect Rect::join(const Rect &o) const
{
	if (empty())
		return o;
	if (o.empty())
		return *this;
	int a = x < o.x ? x : o.x, b = y < o.y ? y : o.y;
	int c = x1() > o.x1() ? x1() : o.x1(), d = y1() > o.y1() ? y1() : o.y1();
	return Rect(a, b, c - a, d - b);
}

// ---- text: UTF-8 as the desktop's Chicago draws it (printable ASCII) ----

// a code point made plain: an accent's letter, a typographer's mark the
// typewriter's (0: dropped)
static const char *plain(unsigned u)
{
	static const struct { unsigned u; const char *s; } t[] = {
		{ 0xA0, " " }, { 0xA9, "(c)" }, { 0xAE, "(R)" }, { 0xB0, "o" }, { 0xB7, "." }, { 0xBF, "?" },
		{ 0xA1, "!" }, { 0xAB, "<<" }, { 0xBB, ">>" }, { 0xD7, "x" }, { 0xF7, "/" },
		{ 0xC6, "AE" }, { 0xE6, "ae" }, { 0xDF, "ss" }, { 0xD8, "O" }, { 0xF8, "o" },
		{ 0x152, "OE" }, { 0x153, "oe" }, { 0x2018, "'" }, { 0x2019, "'" }, { 0x201C, "\"" },
		{ 0x201D, "\"" }, { 0x2013, "-" }, { 0x2014, "--" }, { 0x2026, "..." }, { 0x2022, "*" },
		{ 0x20AC, "EUR" }, { 0x2122, "TM" }, { 0x2192, "->" }, { 0x2190, "<-" },
	};
	for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
		if (t[i].u == u)
			return t[i].s;
	// Latin-1's letters with accents: their own letter
	static const char *l1 = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
	if (u >= 0xC0 && u <= 0xFF) {
		static char one[2];
		one[0] = l1[u - 0xC0];
		one[1] = 0;
		return one;
	}
	if (u >= 0x100 && u < 0x180) {		// (Latin Extended-A: its base, roughly)
		static const char *ea = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
		static char one[2];
		one[0] = ea[u - 0x100] ? ea[u - 0x100] : '?';
		one[1] = 0;
		return one;
	}
	return "?";
}

string to_chicago(const string &s)
{
	string o;
	o.reserve(s.size());
	for (size_t i = 0; i < s.size();) {
		unsigned char c = s[i];
		if (c < 0x80) {
			o += c >= 32 || c == '\t' ? (char)c : ' ';
			i++;
			continue;
		}
		unsigned u = 0;
		int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
		u = c & (0x3F >> n);
		int k;
		for (k = 1; k <= n && i + k < s.size() && ((unsigned char)s[i + k] & 0xC0) == 0x80; k++)
			u = u << 6 | ((unsigned char)s[i + k] & 0x3F);
		if (k <= n || !n)		// (not UTF-8: Latin-1 / Windows' byte)
			u = c, k = 1;
		o += plain(u);
		i += k;
	}
	return o;
}

int font_h() { return nug_font_h(NUG_SYSTEM); }
int font_asc() { return nug_font_ascent(NUG_SYSTEM); }

static int raw_w(const string &c, bool bold)
{
	int w = nug_text_w(NUG_SYSTEM, c.data(), c.size());
	return bold && !c.empty() ? w + (int)c.size() : w;
}

int text_w(const string &s, bool bold) { return raw_w(to_chicago(s), bold); }

// ---- widgets ----

Widget::Widget(Window *w, int x, int y, int ww, int hh)
	: win(w), r(x, y, ww, hh), anchor(A_TL), shown(true), enabled(true)
{
	if (w)
		w->widgets.push_back(this);
}

Widget::~Widget()
{
	if (!win)
		return;
	for (size_t i = 0; i < win->widgets.size(); i++)
		if (win->widgets[i] == this) {
			win->widgets.erase(win->widgets.begin() + i);
			break;
		}
	if (win->focus == this) win->focus = 0;
	if (win->grab == this) win->grab = 0;
	if (win->overlay == this) win->overlay = 0;
}

void Widget::redraw() { if (win) win->dirty(r); }
void Widget::redraw(const Rect &p) { if (win) win->dirty(p.cut(r)); }
void Widget::enable(bool on) { if (enabled != on) { enabled = on; redraw(); } }
void Widget::show(bool on)
{
	if (shown == on)
		return;
	shown = on;
	if (!on && win && win->focus == this)
		win->focus_next(1);
	redraw();
}
bool Widget::has_focus() const { return win && win->focus == this; }
void Widget::take_focus() { if (win) win->set_focus(this); }

void Widget::fill(int x0, int y0, int x1, int y1, int pat) { nug_fill(win->id, x0, y0, x1, y1, pat); }
void Widget::frame(int x0, int y0, int x1, int y1) { nug_frame(win->id, x0, y0, x1, y1); }
void Widget::bits(int x, int y, int w, int h, const unsigned short *b, int how)
{
	nug_bits(win->id, x, y, w, h, b, how);
}

void Widget::text(int x, int y, const string &utf8, int color, bool bold)
{
	string c = to_chicago(utf8);
	for (size_t i = 0; i < c.size(); i += 180) {	// (the SDK's 200 bytes a call)
		string part = c.substr(i, 180);
		if (!bold)
			nug_text(win->id, x, y, NUG_SYSTEM, color, part.data(), part.size());
		else {			// (the Mac's bold: twice, a pixel apart, a pixel wider each)
			int px = x;
			for (size_t k = 0; k < part.size(); k++) {
				nug_text(win->id, px, y, NUG_SYSTEM, color, &part[k], 1);
				nug_text(win->id, px + 1, y, NUG_SYSTEM, color, &part[k], 1);
				px += nug_text_w(NUG_SYSTEM, &part[k], 1) + 1;
			}
		}
		x += raw_w(part, bold);
	}
}

void Widget::text_in(const Rect &b, const string &utf8, int align, int color, bool bold)
{
	string c = to_chicago(utf8);
	int w = raw_w(c, bold);
	if (w > b.w) {			// (cut, "..." at its end)
		int dots = raw_w("...", bold);
		while (!c.empty() && raw_w(c, bold) + dots > b.w)
			c.erase(c.size() - 1);
		c += "...";
		w = raw_w(c, bold);
		if (w > b.w)
			return;
	}
	int x = align < 0 ? b.x : align > 0 ? b.x + b.w - w : b.x + (b.w - w) / 2;
	int y = b.y + (b.h - font_h()) / 2;
	if (!bold)
		nug_text(win->id, x, y, NUG_SYSTEM, color, c.data(), c.size());
	else
		for (size_t k = 0; k < c.size(); k++) {
			nug_text(win->id, x, y, NUG_SYSTEM, color, &c[k], 1);
			nug_text(win->id, x + 1, y, NUG_SYSTEM, color, &c[k], 1);
			x += nug_text_w(NUG_SYSTEM, &c[k], 1) + 1;
		}
}

void Widget::rrect(int x, int y, int w, int h)
{
	int id = win->id;
	nug_fill(id, x + 2, y, x + w - 2, y + 1, NUG_BLACK);
	nug_fill(id, x + 2, y + h - 1, x + w - 2, y + h, NUG_BLACK);
	nug_fill(id, x, y + 2, x + 1, y + h - 2, NUG_BLACK);
	nug_fill(id, x + w - 1, y + 2, x + w, y + h - 2, NUG_BLACK);
	nug_fill(id, x + 1, y + 1, x + 2, y + 2, NUG_BLACK);
	nug_fill(id, x + w - 2, y + 1, x + w - 1, y + 2, NUG_BLACK);
	nug_fill(id, x + 1, y + h - 2, x + 2, y + h - 1, NUG_BLACK);
	nug_fill(id, x + w - 2, y + h - 2, x + w - 1, y + h - 1, NUG_BLACK);
}

// ---- Label ----

Label::Label(Window *w, int x, int y, int ww, int hh, const string &s, int al)
	: Widget(w, x, y, ww, hh), t(s), align(al), bold(false) {}

void Label::set(const string &s)
{
	if (s == t)
		return;
	t = s;
	redraw();
}

void Label::draw(const Rect &)
{
	fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
	text_in(r, t, align, NUG_TEXT_BLACK, bold);
	if (!enabled)
		fill(r.x, r.y, r.x1(), r.y1(), NUG_DIM);
}

// ---- Button ----

Button::Button(Window *w, int x, int y, int ww, int hh, const string &s, bool d)
	: Widget(w, x, y, ww, hh), t(s), def(d), held(false), inside(false)
{
	if (d && w)
		w->def = this;
}

int Button::width_for(const string &s)
{
	int w = text_w(s) + 20;
	return w < 58 ? 58 : w;
}

void Button::draw(const Rect &)
{
	bool inv = held && inside;
	if (nug_colors() > 2) {		// (the color desktop's: its own, its theme's look)
		if (def)
			fill(r.x - 4, r.y - 4, r.x1() + 4, r.y1() + 4, NUG_WHITE);
		else
			fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
		string c = to_chicago(t);
		if (nug_push_button(win->id, r.x, r.y, r.w, r.h, c.c_str(), def, inv, enabled))
			return;
	}
	if (def) {			// (the ring: 4 pixels around, two of them black)
		fill(r.x - 4, r.y - 4, r.x1() + 4, r.y1() + 4, NUG_WHITE);
		rrect(r.x - 4, r.y - 4, r.w + 8, r.h + 8);
		rrect(r.x - 3, r.y - 3, r.w + 6, r.h + 6);
	}
	fill(r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1, inv ? NUG_BLACK : NUG_WHITE);
	fill(r.x, r.y, r.x + 2, r.y + 2, NUG_WHITE);	// (the corners outside)
	fill(r.x1() - 2, r.y, r.x1(), r.y + 2, NUG_WHITE);
	fill(r.x, r.y1() - 2, r.x + 2, r.y1(), NUG_WHITE);
	fill(r.x1() - 2, r.y1() - 2, r.x1(), r.y1(), NUG_WHITE);
	if (inv) {
		fill(r.x + 1, r.y + 1, r.x + 2, r.y + 2, NUG_WHITE);
	}
	rrect(r.x, r.y, r.w, r.h);
	text_in(Rect(r.x + 4, r.y, r.w - 8, r.h), t, 0, inv ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
	if (!enabled)
		fill(r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1, NUG_DIM);
}

bool Button::down(int x, int y, int)
{
	if (!enabled)
		return false;
	held = inside = r.in(x, y);
	redraw();
	return true;
}

void Button::drag(int x, int y)
{
	bool in = r.in(x, y);
	if (in != inside) {
		inside = in;
		redraw();
	}
}

void Button::up(int x, int y)
{
	bool fire = held && r.in(x, y);
	held = inside = false;
	redraw();
	if (fire && on_click)
		on_click();
}

void Button::push()
{
	if (!enabled || !shown)
		return;
	held = inside = true;		// (shown pressed a moment, as the Mac's)
	redraw();
	if (win)
		win->paint();
	usleep(80000);
	held = inside = false;
	redraw();
	if (on_click)
		on_click();
}

// ---- Check ----

Check::Check(Window *w, int x, int y, int ww, int hh, const string &s, bool v)
	: Widget(w, x, y, ww, hh), t(s), on(v) {}

void Check::set(bool v)
{
	if (on == v)
		return;
	on = v;
	redraw();
}

void Check::draw(const Rect &)
{
	int bx = r.x + 2, by = r.y + (r.h - 11) / 2;
	fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
	frame(bx, by, bx + 11, by + 11);
	if (on)				// (a cross, as the Mac's)
		for (int k = 0; k < 9; k++) {
			fill(bx + 1 + k, by + 1 + k, bx + 2 + k, by + 2 + k, NUG_BLACK);
			fill(bx + 9 - k, by + 1 + k, bx + 10 - k, by + 2 + k, NUG_BLACK);
		}
	text_in(Rect(r.x + 18, r.y, r.w - 18, r.h), t, -1);
	if (!enabled)
		fill(r.x, r.y, r.x1(), r.y1(), NUG_DIM);
}

bool Check::down(int, int, int)
{
	if (!enabled)
		return false;
	set(!on);
	if (on_change)
		on_change();
	return true;
}

// ---- Popup ----

Popup::Popup(Window *w, int x, int y, int ww, int hh)
	: Widget(w, x, y, ww, hh), value(-1), open(false), hot(-1), lx(0), ly(0), lw(0), lh(0), top(0), rows(0) {}

void Popup::set_items(const vector<string> &v, int s)
{
	items = v;
	value = v.empty() ? -1 : s >= 0 && s < (int)v.size() ? s : 0;
	redraw();
}

void Popup::set(int v)
{
	if (v == value)
		return;
	value = v;
	redraw();
}

void Popup::draw(const Rect &part)
{
	if (open && !part.cut(list_r()).empty() && part.cut(r).empty()) {
		draw_list(part);
		return;
	}
	fill(r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1, NUG_WHITE);
	frame(r.x, r.y, r.x1(), r.y1());
	for (int i = 0; i < 5; i++)		// (its triangle: a list)
		fill(r.x1() - 16 + i, r.y + (r.h - 5) / 2 + i, r.x1() - 7 - i, r.y + (r.h - 5) / 2 + i + 1, NUG_BLACK);
	text_in(Rect(r.x + 6, r.y, r.w - 26, r.h), text(), -1);
	if (!enabled)
		fill(r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1, NUG_DIM);
	if (open)
		draw_list(part);
}

void Popup::draw_list(const Rect &)
{
	int rh = font_h() + 2;
	fill(lx, ly, lx + lw - 1, ly + lh - 1, NUG_WHITE);
	frame(lx, ly, lx + lw - 1, ly + lh - 1);
	fill(lx + 2, ly + lh - 1, lx + lw, ly + lh, NUG_BLACK);	// (its shadow)
	fill(lx + lw - 1, ly + 2, lx + lw, ly + lh, NUG_BLACK);
	for (int k = 0; k < rows; k++) {
		int i = top + k, ry = ly + 1 + k * rh;
		if (i >= (int)items.size())
			break;
		bool h = i == hot;
		if (h)
			fill(lx + 1, ry, lx + lw - 2, ry + rh, NUG_BLACK);
		text_in(Rect(lx + 14, ry, lw - 20, rh), items[i], -1, h ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
		if (i == value) {		// (a check by the one chosen)
			static const unsigned short ck[7] = { 0x0200, 0x0600, 0x0C00, 0x9800, 0xF000, 0x6000, 0x2000 };
			bits(lx + 3, ry + (rh - 7) / 2, 7, 7, ck, h ? NUG_CLEAR : NUG_OR);
		}
	}
	if (top > 0)
		text_in(Rect(lx + lw - 14, ly + 1, 10, rh), "^", 0);
	if (top + rows < (int)items.size())
		text_in(Rect(lx + lw - 14, ly + lh - rh - 1, 10, rh), "v", 0);
}

bool Popup::down(int x, int y, int)
{
	if (open) {		// (open from a click: this one picks, or closes it)
		if (stuck)
			nug_moves(win->id, win->moves);
		stuck = false;
		moved = true;
		drag(x, y);
		return true;
	}
	if (!enabled || items.empty())
		return false;
	stuck = false;
	moved = false;
	int rh = font_h() + 2;
	rows = items.size();
	int maxrows = (win->h - 4) / rh;
	if (rows > maxrows)
		rows = maxrows;
	lh = rows * rh + 3;
	lw = r.w;
	for (size_t i = 0; i < items.size(); i++)
		if (text_w(items[i]) + 30 > lw)
			lw = text_w(items[i]) + 30;
	if (lw > win->w - 4)
		lw = win->w - 4;
	lx = r.x;
	if (lx + lw > win->w - 2)
		lx = win->w - 2 - lw;
	// (as the Mac's: the choice over the button, the rest above and below)
	top = value > rows / 2 ? value - rows / 2 : 0;
	if (top + rows > (int)items.size())
		top = items.size() - rows;
	ly = r.y - (value - top) * rh - 1;
	if (ly < 2)
		ly = 2;
	if (ly + lh > win->h - 2)
		ly = win->h - 2 - lh;
	hot = value;
	open = true;
	win->overlay = this;
	win->dirty(list_r());
	return true;
}

void Popup::drag(int x, int y)
{
	if (!open || stuck)
		return;
	if (!r.in(x, y))
		moved = true;
	int rh = font_h() + 2, h = -1;
	if (x >= lx && x < lx + lw && y >= ly && y < ly + lh - 2)
		h = top + (y - ly - 1) / rh;
	// (held past its top or bottom: the list scrolled)
	if (y < ly + rh && top > 0 && x >= lx && x < lx + lw) {
		top--;
		h = top;
		win->dirty(list_r());
	} else if (y >= ly + lh - rh - 2 && top + rows < (int)items.size() && x >= lx && x < lx + lw) {
		top++;
		h = top + rows - 1;
		win->dirty(list_r());
	}
	if (h >= (int)items.size())
		h = -1;
	if (h != hot) {
		hot = h;
		win->dirty(list_r());
	}
}

// the list away (the window's moves as they were)
void Popup::close_list()
{
	if (stuck)
		nug_moves(win->id, win->moves);
	stuck = false;
	Rect was = list_r();
	open = false;
	win->overlay = 0;
	win->dirty(was);		// (what's under it, drawn again)
	redraw();
}

void Popup::hover(int x, int y)
{
	if (!open || !stuck)
		return;
	int rh = font_h() + 2, h = -1;
	if (x >= lx && x < lx + lw && y >= ly + 1 && y < ly + 1 + rows * rh)
		h = top + (y - ly - 1) / rh;
	if (h >= (int)items.size())
		h = -1;
	if (h != hot) {		// (only the two rows: what was lit, what is)
		int was = hot;
		hot = h;
		for (int k : { was, h })
			if (k >= top && k < top + rows)
				win->dirty(Rect(lx, ly + 1 + (k - top) * rh, lw, rh));
	}
}

void Popup::up(int x, int y)
{
	if (!open)
		return;
	// (a click on it, the pointer not moved off, nothing else chosen: it
	// stays open, as the desktop's menus do, for a click on a choice)
	if (!stuck && !moved && r.in(x, y) && (hot == value || hot < 0)) {
		stuck = true;
		nug_moves(win->id, 1);	// (its choices lit as the pointer goes over them)
		return;
	}
	close_list();
	if (hot >= 0 && (hot != value || every)) {
		value = hot;
		if (on_change)
			on_change();
	}
}

// ---- Field ----

Field::Field(Window *w, int x, int y, int ww, int hh, int cap)
	: Widget(w, x, y, ww, hh), secret(false), scroll(0)
{
	buf = (char *)calloc(1, cap + 1);
	nf_init(&f, buf, cap + 1);
}

Field::~Field() { free(buf); }

void Field::set(const string &s)
{
	nf_set(&f, s.c_str());
	scroll = 0;
	redraw();
}

void Field::select_all()
{
	nf_all(&f);
	redraw();
}

string Field::shown_text() const
{
	if (secret)
		return string(f.len, '*');
	return to_chicago(string(f.s, f.len));
}

// (Chicago's widths of the shown text: one byte a character -- secret's
// stars, or what to_chicago made of it, its lengths differing from the
// UTF-8's: index_at and the drawing work on the shown text, the caret's
// index mapped through the text's characters)
static int shown_index(const string &utf8, int i)	// (the shown text's index for UTF-8's i)
{
	return (int)to_chicago(utf8.substr(0, i)).size();
}

int Field::index_at(int x) const
{
	string s(f.s, f.len);
	int px = r.x + 4 - scroll, best = 0;
	// (a character at a time: its middle)
	for (int i = 0; i <= (int)s.size();) {
		int ni = i + 1;
		while (ni < (int)s.size() && ((unsigned char)s[ni] & 0xC0) == 0x80)
			ni++;
		string seg = secret ? string(1, '*') : to_chicago(s.substr(i, ni - i));
		int cw = nug_text_w(NUG_SYSTEM, seg.data(), seg.size());
		if (i >= (int)s.size() || x < px + cw / 2)
			return i;
		px += cw;
		best = ni;
		i = ni;
	}
	return best;
}

void Field::draw(const Rect &)
{
	fill(r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1, NUG_WHITE);
	frame(r.x, r.y, r.x1(), r.y1());
	string s(f.s, f.len), sh = shown_text();
	int inner = r.w - 8;
	// (the caret kept in sight)
	int cx = nug_text_w(NUG_SYSTEM, sh.data(), secret ? f.c : shown_index(s, f.c));
	if (cx - scroll > inner)
		scroll = cx - inner;
	if (cx - scroll < 0)
		scroll = cx;
	int tw = nug_text_w(NUG_SYSTEM, sh.data(), sh.size());
	if (scroll > 0 && tw - scroll < inner)
		scroll = tw - inner > 0 ? tw - inner : 0;
	int x = r.x + 4 - scroll, ty = r.y + (r.h - font_h()) / 2;
	nug_clip(win->id, r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1);
	// (only what's inside drawn: the characters wholly in, a run at a time)
	int a = 0, px = x;
	while (a < (int)sh.size() && px + nug_text_w(NUG_SYSTEM, &sh[a], 1) <= r.x + 2) {
		px += nug_text_w(NUG_SYSTEM, &sh[a], 1);
		a++;
	}
	int b = a, qx = px;
	while (b < (int)sh.size() && qx + nug_text_w(NUG_SYSTEM, &sh[b], 1) <= r.x1() - 2) {
		qx += nug_text_w(NUG_SYSTEM, &sh[b], 1);
		b++;
	}
	if (b > a)
		nug_text(win->id, px, ty, NUG_SYSTEM, NUG_TEXT_BLACK, &sh[a], b - a > 190 ? 190 : b - a);
	if (!f.len && !hint.empty() && !has_focus()) {
		text_in(Rect(r.x + 4, r.y + 1, r.w - 8, r.h - 2), hint, -1);
		fill(r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1, NUG_DIM);
	}
	if (has_focus() && enabled) {
		int s0, s1;
		if (nf_sel(&f, &s0, &s1)) {
			int i0 = secret ? s0 : shown_index(s, s0), i1 = secret ? s1 : shown_index(s, s1);
			int x0 = x + nug_text_w(NUG_SYSTEM, sh.data(), i0), x1 = x + nug_text_w(NUG_SYSTEM, sh.data(), i1);
			fill(x0, ty, x1, ty + font_h(), NUG_INVERT);
		} else
			fill(x + cx, ty, x + cx + 1, ty + font_h(), NUG_BLACK);
	}
	nug_clip_off();
	if (!enabled)
		fill(r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1, NUG_DIM);
}

bool Field::down(int x, int, int clicks)
{
	if (!enabled)
		return false;
	take_focus();
	if (nug_mods() & NUG_MOD_SHIFT)
		nf_shift(&f, index_at(x));
	else
		nf_down(&f, index_at(x), clicks > 3 ? 3 : clicks);
	redraw();
	return true;
}

void Field::drag(int x, int)
{
	if (nf_drag(&f, index_at(x)))
		redraw();
}

bool Field::key(const KeyEv &k)
{
	if (k.key == K_RETURN) {
		if (on_enter) {
			on_enter();
			return true;
		}
		return false;
	}
	if (k.key == K_TAB || k.key == K_ESCAPE || k.key == K_UP || k.key == K_DOWN)
		return false;
	int used = 0, ch = nf_key(&f, k.raw, k.n, &used);
	if (!used)
		return false;
	if (ch) {
		redraw();
		if ((ch & NF_TEXT) && on_change)
			on_change();
	}
	return true;
}

void Field::focused(bool on)
{
	(void)on;
	redraw();
}

bool Field::edit(int id)
{
	int ch = 0;
	switch (id) {
	case NUG_MCUT: ch = secret ? 0 : nf_cut(&f); break;
	case NUG_MCOPY: if (!secret) nf_copy(&f); break;
	case NUG_MPASTE: ch = nf_paste(&f); break;
	case NUG_MCLEAR: ch = nf_clear(&f); break;
	case NUG_MSELALL: ch = nf_all(&f); break;
	default: return false;
	}
	redraw();
	if ((ch & NF_TEXT) && on_change)
		on_change();
	return true;
}

bool Field::can_edit(int id) const
{
	int s0, s1;
	bool sel = nf_sel(&f, &s0, &s1);
	switch (id) {
	case NUG_MCUT: case NUG_MCOPY: return sel && !secret;
	case NUG_MCLEAR: return sel;
	case NUG_MPASTE: case NUG_MSELALL: return true;
	}
	return false;
}

// ---- Scroll ----

static const unsigned short up_arrow[9] = { 0x0400, 0x0A00, 0x1100, 0x2080, 0x4040, 0xF1E0, 0x1100, 0x1100, 0x1F00 };
static const unsigned short down_arrow[9] = { 0x1F00, 0x1100, 0x1100, 0xF1E0, 0x4040, 0x2080, 0x1100, 0x0A00, 0x0400 };
static const unsigned short left_arrow[11] = { 0x0400, 0x0C00, 0x1400, 0x2780, 0x4080, 0x8080, 0x4080, 0x2780, 0x1400, 0x0C00, 0x0400 };
static const unsigned short right_arrow[11] = { 0x1000, 0x1800, 0x1400, 0xF200, 0x8100, 0x8080, 0x8100, 0xF200, 0x1400, 0x1800, 0x1000 };
#define SBW 16
#define REP_DELAY 350		// (held: the first repeat after this, ms)
#define REP_LINE 60
#define REP_PAGE 120

Scroll::Scroll(Window *w, int x, int y, int ww, int hh)
	: Widget(w, x, y, ww, hh), value(0), max(0), page(1), held(0), grab(0), thumb_drawn(-2),
	  px(0), py(0), rep_t(0) {}

Scroll::~Scroll()
{
	if (rep_t)
		App::get().cancel(rep_t);
}

int Scroll::thumb_y() const
{
	int len = across() ? r.w : r.h, at = across() ? r.x : r.y;
	int track = len - 2 * SBW;
	if (max <= 0 || track < SBW)
		return -1;
	int v = value > max ? max : value < 0 ? 0 : value;
	return at + SBW + (int)((long long)(track - SBW) * v / max);
}

// an arrow's box: 1 up (left), 2 down (right)
Rect Scroll::arrow_box(int which) const
{
	if (across())
		return Rect(which == 1 ? r.x : r.x1() - SBW, r.y, SBW, SBW);
	return Rect(r.x, which == 1 ? r.y : r.y1() - SBW, SBW, SBW);
}

void Scroll::set(int v, int mx, int pg)
{
	if (mx < 0) mx = 0;
	if (v > mx) v = mx;
	if (v < 0) v = 0;
	if (v == value && mx == max && pg == page)
		return;
	value = v;
	max = mx;
	page = pg < 1 ? 1 : pg;
	if (thumb_y() != thumb_drawn)
		redraw();
}

void Scroll::draw(const Rect &)
{
	int x = r.x, y = r.y, w = r.w, h = r.h, ty = thumb_y();
	thumb_drawn = ty;
	if (across()) {
		fill(x + 1, y + 1, x + w - 1, y + SBW - 1, NUG_WHITE);
		frame(x, y, x + w, y + SBW);
		fill(x + SBW - 1, y, x + SBW, y + SBW, NUG_BLACK);
		fill(x + w - SBW, y, x + w - SBW + 1, y + SBW, NUG_BLACK);
		bits(x + 3, y + 3, 9, 11, left_arrow, NUG_OR);
		bits(x + w - SBW + 3, y + 3, 9, 11, right_arrow, NUG_OR);
		if (held == 1)
			fill(x + 1, y + 1, x + SBW - 1, y + SBW - 1, NUG_INVERT);
		if (held == 2)
			fill(x + w - SBW + 1, y + 1, x + w - 1, y + SBW - 1, NUG_INVERT);
		if (ty >= 0 && enabled) {
			fill(x + SBW, y + 1, x + w - SBW, y + SBW - 1, NUG_GRAY);
			fill(ty, y + 1, ty + SBW, y + SBW - 1, NUG_WHITE);
			frame(ty, y, ty + SBW, y + SBW);
		}
		return;
	}
	fill(x + 1, y + 1, x + SBW - 1, y + h - 1, NUG_WHITE);
	frame(x, y, x + SBW, y + h);
	fill(x, y + SBW - 1, x + SBW, y + SBW, NUG_BLACK);
	fill(x, y + h - SBW, x + SBW, y + h - SBW + 1, NUG_BLACK);
	bits(x + 3, y + 3, 11, 9, up_arrow, NUG_OR);
	bits(x + 3, y + h - SBW + 3, 11, 9, down_arrow, NUG_OR);
	if (held == 1)
		fill(x + 1, y + 1, x + SBW - 1, y + SBW - 1, NUG_INVERT);
	if (held == 2)
		fill(x + 1, y + h - SBW + 1, x + SBW - 1, y + h - 1, NUG_INVERT);
	if (ty >= 0 && enabled) {
		fill(x + 1, y + SBW, x + SBW - 1, y + h - SBW, NUG_GRAY);
		fill(x + 1, ty, x + SBW - 1, ty + SBW, NUG_WHITE);
		frame(x, ty, x + SBW, ty + SBW);
	}
}

void Scroll::step(int d)
{
	int v = value + d;
	if (v < 0) v = 0;
	if (v > max) v = max;
	if (v == value)
		return;
	value = v;
	if (thumb_y() != thumb_drawn)
		redraw();
	if (on_change)
		on_change();
}

// the pointer still over what's held (an arrow; the track short of the thumb)
bool Scroll::over_held() const
{
	if (held == 1 || held == 2)
		return arrow_box(held).in(px, py);
	int p = across() ? px : py, q = across() ? py : px, lo = across() ? r.y : r.x;
	int at = across() ? r.x : r.y, end = across() ? r.x1() : r.y1(), ty = thumb_y();
	if (q < lo || q >= lo + SBW || p < at + SBW || p >= end - SBW || ty < 0)
		return false;
	return held == 3 ? p < ty : p >= ty + SBW;
}

void Scroll::rep()
{
	rep_t = 0;
	if (held < 1 || held > 4)
		return;
	if (over_held())
		step(held == 1 ? -1 : held == 2 ? 1 : held == 3 ? -page : page);
	// (the next from when this one's drawn: a slow draw doesn't pile up)
	rep_t = App::get().after(held <= 2 ? REP_LINE : REP_PAGE, [this] { rep(); });
}

bool Scroll::down(int x, int y, int)
{
	if (!enabled || max <= 0)
		return true;
	int ty = thumb_y(), p = across() ? x : y, at = across() ? r.x : r.y;
	int end = across() ? r.x1() : r.y1();
	if (p < at + SBW) held = 1;
	else if (p >= end - SBW) held = 2;
	else if (ty >= 0 && p >= ty && p < ty + SBW) { held = 5; grab = p - ty; }
	else held = p < ty ? 3 : 4;
	px = x, py = y;
	if (held <= 2)
		redraw(arrow_box(held));
	step(held == 1 ? -1 : held == 2 ? 1 : held == 3 ? -page : held == 4 ? page : 0);
	if (held <= 4) {
		if (rep_t)
			App::get().cancel(rep_t);
		rep_t = App::get().after(REP_DELAY, [this] { rep(); });
	}
	return true;
}

void Scroll::drag(int x, int y)
{
	px = x, py = y;
	if (held == 5) {
		int len = across() ? r.w : r.h, at = across() ? r.x : r.y;
		int track = len - 3 * SBW, pos = (across() ? x : y) - grab - at - SBW;
		if (track <= 0)
			return;
		int v = (int)((long long)pos * max / track);
		step(v - value);
	}
}

void Scroll::up(int, int)
{
	int h = held;
	held = 0;
	if (rep_t) {
		App::get().cancel(rep_t);
		rep_t = 0;
	}
	if (h == 1 || h == 2)
		redraw(arrow_box(h));
}

// ---- Tabs ----

#define TAB_H 20

Tabs::Tabs(Window *w, int x, int y, int ww, int hh, const vector<string> &n)
	: Widget(w, x, y, ww, hh), value(0), names(n), pages(n.size()) {}

// (a tab's room beside its name: 16, less when the names would run past
// the frame -- 6 at the least)
int Tabs::pad() const
{
	int n = (int)names.size(), sum = 0;
	for (int k = 0; k < n; k++)
		sum += text_w(names[k], true) + 4;
	int p = n ? (r.w - 16 - sum) / n : 16;
	return p > 16 ? 16 : p < 6 ? 6 : p;
}

int Tabs::tab_x(int i) const
{
	int x = r.x + 8, p = pad();
	for (int k = 0; k < i; k++)
		x += text_w(names[k], true) + p + 4;
	return x;
}

int Tabs::width_for(const vector<string> &n)
{
	int sum = 16;
	for (size_t k = 0; k < n.size(); k++)
		sum += text_w(n[k], true) + 20;
	return sum;
}

Rect Tabs::page_r() const { return Rect(r.x + 1, r.y + TAB_H, r.w - 2, r.h - TAB_H - 1); }

Widget *Tabs::add(int page, Widget *x)
{
	if (page >= 0 && page < (int)pages.size()) {
		pages[page].push_back(x);
		x->show(page == value);
		// (its scroll bar, a widget of its own: with it)
		Scroll *sb = x->scroll_bar();
		if (sb) {
			pages[page].push_back(sb);
			sb->show(page == value);
		}
	}
	return x;
}

void Tabs::set(int page)
{
	if (page < 0 || page >= (int)pages.size() || page == value)
		return;
	for (size_t i = 0; i < pages[value].size(); i++)
		pages[value][i]->show(false);
	value = page;
	for (size_t i = 0; i < pages[value].size(); i++)
		pages[value][i]->show(true);
	redraw();
	if (on_change)
		on_change();
}

void Tabs::draw(const Rect &)
{
	fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
	int fy = r.y + TAB_H - 1;		// (the page's frame's top)
	frame(r.x, fy, r.x1(), r.y1());
	for (int i = 0; i < (int)names.size(); i++) {
		int x0 = tab_x(i), x1 = x0 + text_w(names[i], true) + pad();
		bool on = i == value;
		int y0 = on ? r.y : r.y + 3;
		// (a tab: its top's corners cut, as the desktop's buttons are)
		fill(x0 + 2, y0, x1 - 2, y0 + 1, NUG_BLACK);
		fill(x0 + 1, y0 + 1, x0 + 2, y0 + 2, NUG_BLACK);
		fill(x1 - 2, y0 + 1, x1 - 1, y0 + 2, NUG_BLACK);
		fill(x0, y0 + 2, x0 + 1, fy + 1, NUG_BLACK);
		fill(x1 - 1, y0 + 2, x1, fy + 1, NUG_BLACK);
		if (on)		// (the picked one open into its page: no line under it)
			fill(x0 + 1, fy, x1 - 1, fy + 1, NUG_WHITE);
		text_in(Rect(x0 + 1, y0 + 1, x1 - x0 - 2, fy - y0 - 1), names[i], 0, NUG_TEXT_BLACK, on);
	}
}

bool Tabs::down(int x, int y, int)
{
	if (y >= r.y + TAB_H)
		return false;
	for (int i = 0; i < (int)names.size(); i++)
		if (x >= tab_x(i) && x < tab_x(i) + text_w(names[i], true) + pad())
			set(i);
	return true;
}

// ---- Progress ----

Progress::Progress(Window *w, int x, int y, int ww, int hh) : Widget(w, x, y, ww, hh), value(0), px(0) {}

int Progress::fill_px(double v) const
{
	if (v < 0) v = 0;
	if (v > 1) v = 1;
	return (int)((r.w - 2) * v + 0.5);
}

void Progress::set(double v)
{
	int n = fill_px(v);
	value = v;
	if (n == px)
		return;
	if (n > px && shown)	// (on: only the new part)
		redraw(Rect(r.x + 1 + px, r.y + 1, n - px, r.h - 2));
	else
		redraw();
	px = n;
}

void Progress::draw(const Rect &)
{
	int n = fill_px(value);
	frame(r.x, r.y, r.x1(), r.y1());
	if (n > 0)
		fill(r.x + 1, r.y + 1, r.x + 1 + n, r.y1() - 1, NUG_GRAY);
	if (n < r.w - 2)
		fill(r.x + 1 + n, r.y + 1, r.x1() - 1, r.y1() - 1, NUG_WHITE);
}

// ---- Splitter ----

Splitter::Splitter(Window *w, int x, int y, int ww, int hh)
	: Widget(w, x, y, ww, hh), lo(0), hi(10000), grab(0), at(-1) {}

void Splitter::draw(const Rect &)
{
	fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
	// (a grip in its middle: three dots)
	if (r.w > r.h) {
		int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
		for (int k = -1; k <= 1; k++)
			fill(cx + 4 * k - 1, cy - 1, cx + 4 * k + 1, cy + 1, NUG_BLACK);
	} else {
		int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
		for (int k = -1; k <= 1; k++)
			fill(cx - 1, cy + 4 * k - 1, cx + 1, cy + 4 * k + 1, NUG_BLACK);
	}
}

// the line where it'd go (its top or left at p), inverted -- again: off
void Splitter::line(int p)
{
	nug_clip_off();
	if (r.w > r.h)
		nug_fill(win->id, r.x, p + r.h / 2 - 1, r.x1(), p + r.h / 2 + 1, NUG_INVERT);
	else
		nug_fill(win->id, p + r.w / 2 - 1, r.y, p + r.w / 2 + 1, r.y1(), NUG_INVERT);
}

bool Splitter::down(int x, int y, int)
{
	bool ud = r.w > r.h;
	grab = ud ? y - r.y : x - r.x;
	at = ud ? r.y : r.x;
	win->paint();			// (what's pending drawn first: under the line)
	line(at);
	return true;
}

void Splitter::drag(int x, int y)
{
	if (at < 0)
		return;
	int p = clamp((r.w > r.h ? y : x) - grab);
	if (p == at)
		return;
	line(at);
	at = p;
	line(at);
}

void Splitter::up(int, int)
{
	if (at < 0)
		return;
	int p = at;
	line(at);
	at = -1;
	if (p != (r.w > r.h ? r.y : r.x) && on_moved)
		on_moved(p);
}

// ---- List ----

List::List(Window *w, int x, int y, int ww, int hh, bool m)
	: Widget(w, x, y, ww, hh), multi(m), cur(-1), top(0), anchor_row(-1)
{
	row_h = font_h() + 1;
	sb = new Scroll(w, x + ww - SBW, y, SBW, hh);
	sb->on_change = [this] { scroll_to(sb->value); };
}

int List::rows_shown() const { int k = (r.h - 2) / row_h; return k < 1 ? 1 : k; }

Rect List::row_rect(int i) const
{
	return Rect(r.x + 1, r.y + 1 + (i - top) * row_h, r.w - SBW - 1, row_h);
}

// (the window's own teardown deletes the scroll bar itself: win is 0 then)
List::~List() { if (win) delete sb; }

void List::moved()
{
	sb->r = Rect(r.x1() - SBW, r.y, SBW, r.h);
	sync_sel();
}

void List::sync_sel()
{
	int k = n();
	sel.resize(k, 0);
	if (cur >= k)
		cur = k - 1;
	int mt = k - rows_shown();
	if (mt < 0) mt = 0;
	if (top > mt) top = mt;
	sb->set(top, mt, rows_shown() - 1);
}

void List::changed()
{
	sync_sel();
	redraw();
}

void List::changed_row(int i)
{
	if (i >= top && i < top + rows_shown())
		redraw(row_rect(i));
}

vector<int> List::picked_rows() const
{
	vector<int> v;
	for (size_t i = 0; i < sel.size(); i++)
		if (sel[i])
			v.push_back(i);
	return v;
}

void List::select(int row, bool only)
{
	sync_sel();
	if (only)
		for (size_t i = 0; i < sel.size(); i++)
			if (sel[i] && (int)i != row) {
				sel[i] = 0;
				changed_row(i);
			}
	if (row >= 0 && row < (int)sel.size() && !sel[row]) {
		sel[row] = 1;
		changed_row(row);
	}
	int was = cur;
	cur = row;
	anchor_row = row;
	if (was != cur) {
		changed_row(was);
		changed_row(cur);
	}
	make_visible(row);
	if (on_select)
		on_select();
}

void List::make_visible(int row)
{
	if (row < 0)
		return;
	if (row < top)
		scroll_to(row);
	else if (row >= top + rows_shown())
		scroll_to(row - rows_shown() + 1);
}

void List::scroll_to(int t)
{
	int mt = n() - rows_shown();
	if (mt < 0) mt = 0;
	if (t > mt) t = mt;
	if (t < 0) t = 0;
	if (t == top)
		return;
	int d = t - top, rs = rows_shown();
	top = t;
	sb->set(top, mt, rs - 1);
	// (the rows that stay, moved; only those that come into sight drawn)
	if (d > -rs && d < rs && win) {
		int y0 = r.y + 1, y1 = r.y + 1 + rs * row_h, x0 = r.x + 1, x1 = r.x1() - SBW;
		win->paint();			// (what's pending first: it'd move with it)
		nug_scroll(win->id, x0, y0, x1, y1, 0, -d * row_h);
		if (d > 0)
			redraw(Rect(x0, y1 - d * row_h, x1 - x0, d * row_h));
		else
			redraw(Rect(x0, y0, x1 - x0, -d * row_h));
	} else
		redraw();
}

void List::draw_row(int i, const Rect &)
{
	Rect rr = row_rect(i);
	if (rr.y1() > r.y1() - 1)
		rr.h = r.y1() - 1 - rr.y;
	if (rr.h <= 0)
		return;
	bool on = i < n() && picked(i);
	fill(rr.x, rr.y, rr.x1(), rr.y1(), on ? NUG_BLACK : NUG_WHITE);
	if (i >= n())
		return;
	int x = rr.x + 4, line = 0, lh = font_h() + 1, lines = 1;
	for (size_t c = 0; c < cols.size(); c++)
		if (cols[c].line + 1 > lines)
			lines = cols[c].line + 1;
	if (lines > 1)		// (two lines: their room shared, the gap above and below)
		lh = rr.h / lines;
	bool b = bold && bold(i);
	for (size_t c = 0; c < cols.size() || (cols.empty() && c == 0); c++) {
		int cl = cols.empty() ? 0 : cols[c].line;
		if (cl != line) {	// (the next line: from the left again)
			line = cl;
			x = rr.x + 4;
		}
		int cw = cols.empty() || !cols[c].w ? rr.x1() - 3 - x : cols[c].w;
		if (cw > rr.x1() - 3 - x)
			cw = rr.x1() - 3 - x;
		if (cw <= 0)
			continue;
		string s = cell ? cell(i, c) : "";
		if (!s.empty())
			text_in(Rect(x, rr.y + line * lh, cw - 4, lines > 1 ? lh : rr.h), s,
				cols.empty() ? -1 : cols[c].align, on ? NUG_TEXT_WHITE : NUG_TEXT_BLACK,
				b && (lines == 1 || line == 0));
		x += cw;
	}
	if (lines > 1 && !on && i + 1 < n())	// (a hairline between rows of two lines)
		fill(rr.x + 4, rr.y1() - 1, rr.x1() - 4, rr.y1(), NUG_GRAY);
	if (i == cur && !on && has_focus() && multi)	// (the caret's row, framed)
		fill(rr.x, rr.y1() - 1, rr.x1(), rr.y1(), NUG_GRAY);
}

void List::draw(const Rect &part)
{
	sync_sel();
	if (part.x < r.x + 1 || part.y < r.y + 1 || part.x1() > r.x1() - SBW || part.y1() > r.y1() - 1)
		frame(r.x, r.y, r.x1() - SBW + 1, r.y1());
	int rs = rows_shown();
	for (int k = 0; k < rs; k++) {
		Rect rr = row_rect(top + k);
		if (!rr.cut(part).empty())
			draw_row(top + k, part);
	}
	int yb = r.y + 1 + rs * row_h;		// (below the last row)
	if (yb < r.y1() - 1)
		fill(r.x + 1, yb, r.x1() - SBW, r.y1() - 1, NUG_WHITE);
	if (!enabled)
		fill(r.x + 1, r.y + 1, r.x1() - SBW, r.y1() - 1, NUG_DIM);
}

bool List::down(int x, int y, int clicks)
{
	(void)x;
	if (!enabled)
		return false;
	take_focus();
	int i = top + (y - r.y - 1) / row_h;
	if (i >= n()) {
		if (!(nug_mods() & (NUG_MOD_SHIFT | NUG_MOD_CMD)))
			select(-1);
		return true;
	}
	int mods = nug_mods();
	if (multi && (mods & NUG_MOD_CMD)) {		// (one more, or one less)
		sync_sel();
		sel[i] = !sel[i];
		int was = cur;
		cur = i;
		anchor_row = i;
		changed_row(i);
		changed_row(was);
		if (on_select) on_select();
	} else if (multi && (mods & NUG_MOD_SHIFT) && anchor_row >= 0) {	// (a run)
		sync_sel();
		int a = anchor_row < i ? anchor_row : i, b = anchor_row < i ? i : anchor_row;
		for (int k = 0; k < (int)sel.size(); k++) {
			char v = k >= a && k <= b;
			if (sel[k] != v) { sel[k] = v; changed_row(k); }
		}
		int was = cur;
		cur = i;
		changed_row(was);
		if (on_select) on_select();
	} else
		select(i);
	if (clicks >= 2 && on_open)
		on_open(i);
	return true;
}

void List::drag(int, int y)
{
	int i = top + (y - r.y - 1) / row_h;
	if (y < r.y && top > 0) i = top - 1;
	if (i < 0) i = 0;
	if (i >= n()) i = n() - 1;
	if (i >= 0 && i != cur && !multi)
		select(i);
}

bool List::key(const KeyEv &k)
{
	if (on_key && on_key(k))
		return true;
	int m = n();
	int c = k.key == K_CHAR ? k.c : 0;
	if (k.key == K_UP || c == 'w' || c == 'W') {
		if (m) select(cur > 0 ? cur - 1 : 0);
		return true;
	}
	if (k.key == K_DOWN || c == 's' || c == 'S') {
		if (m) select(cur < m - 1 ? cur + 1 : m - 1);
		return true;
	}
	if (k.key == K_PGUP) { if (m) select(cur - rows_shown() > 0 ? cur - rows_shown() : 0); return true; }
	if (k.key == K_PGDN) { if (m) select(cur + rows_shown() < m ? cur + rows_shown() : m - 1); return true; }
	if (k.key == K_HOME) { if (m) select(0); return true; }
	if (k.key == K_END) { if (m) select(m - 1); return true; }
	if ((k.key == K_RETURN || c == 'd' || c == 'D') && cur >= 0 && on_open) {
		on_open(cur);
		return true;
	}
	return false;
}

void List::focused(bool) { if (cur >= 0) changed_row(cur); }

// ---- Window ----

Window::Window(int ww, int hh, const string &t, int flags, int x, int y)
	: w(ww), h(hh), focus(0), grab(0), overlay(0), def(0), cancel(0), modal(false), closed(false),
	  moves((flags & NUG_MOVES) != 0)
{
	// (its close box only asks: on_close may keep it open)
	id = x >= 0 ? nug_window_at(ww, hh, flags | NUG_ASK_CLOSE, to_chicago(t).c_str(), x, y)
		    : nug_window(ww, hh, flags | NUG_ASK_CLOSE, to_chicago(t).c_str());
	App::get().windows.push_back(this);
	App::get().front = this;
	dirty_all();
}

Window::~Window()
{
	close();
	while (!widgets.empty()) {
		Widget *x = widgets.back();
		widgets.pop_back();
		x->win = 0;
		delete x;
	}
}

void Window::title(const string &t) { if (id >= 0) nug_title(id, to_chicago(t).c_str()); }
void Window::place(int x, int y) { if (id >= 0) nug_place(id, x, y); }

void Window::close()
{
	if (closed)
		return;
	closed = true;
	if (id >= 0)
		nug_close(id);
	App &a = App::get();
	for (size_t i = 0; i < a.windows.size(); i++)
		if (a.windows[i] == this) {
			a.windows.erase(a.windows.begin() + i);
			break;
		}
	if (a.front == this)
		a.front = a.windows.empty() ? 0 : a.windows.back();
}

void Window::dirty(const Rect &r)
{
	Rect c = r.cut(Rect(0, 0, w, h));
	if (c.empty())
		return;
	// (joined with one it touches: fewer, bigger)
	for (size_t i = 0; i < todo.size(); i++)
		if (!Rect(todo[i].x - 1, todo[i].y - 1, todo[i].w + 2, todo[i].h + 2).cut(c).empty()) {
			todo[i] = todo[i].join(c);
			return;
		}
	todo.push_back(c);
}

void Window::dirty_all() { todo.clear(); todo.push_back(Rect(0, 0, w, h)); }

void Window::paint()
{
	if (closed || id < 0 || todo.empty())
		return;
	vector<Rect> t;
	t.swap(todo);
	for (size_t k = 0; k < t.size(); k++) {
		const Rect &p = t[k];
		nug_fill(id, p.x, p.y, p.x1(), p.y1(), NUG_WHITE);	// (then what's in it)
		for (size_t i = 0; i < widgets.size(); i++) {
			Widget *x = widgets[i];
			if (!x->shown || x == overlay)
				continue;
			Rect wr = x->r;
			Button *b = dynamic_cast<Button *>(x);
			if (b && b->def)
				wr = Rect(wr.x - 4, wr.y - 4, wr.w + 8, wr.h + 8);
			Rect c = wr.cut(p);
			if (c.empty())
				continue;
			nug_clip(id, c.x, c.y, c.x1(), c.y1());
			x->draw(c);
			nug_clip_off();
		}
		if (overlay) {
			Popup *pp = dynamic_cast<Popup *>(overlay);
			Rect lr = pp ? pp->list_r() : overlay->r;
			Rect c = lr.cut(p);
			if (!c.empty()) {
				nug_clip(id, lr.x, lr.y, lr.x1(), lr.y1());
				if (pp)
					pp->draw_list(c);
				else
					overlay->draw(c);
				nug_clip_off();
			}
		}
	}
	pointers();
	nug_show();
}

// the pointer's shape over each widget that has one of its own (a divider's
// arrows), to the desktop -- only when they've changed
void Window::pointers()
{
	vector<short> a;
	for (size_t i = 0; i < widgets.size(); i++) {
		Widget *x = widgets[i];
		int k = x->shown && x->enabled ? x->pointer() : NUG_PTR_ARROW;
		if (k == NUG_PTR_ARROW)
			continue;
		short v[5] = { (short)x->r.x, (short)x->r.y, (short)x->r.x1(), (short)x->r.y1(), (short)k };
		a.insert(a.end(), v, v + 5);
	}
	if (a == ptr_sent)
		return;
	ptr_sent = a;
	nug_pointer_areas(id, a.data(), a.size() / 5);
}

void Window::set_focus(Widget *x)
{
	if (x == focus)
		return;
	Widget *was = focus;
	focus = x;
	if (was)
		was->focused(false);
	if (x)
		x->focused(true);
}

void Window::focus_next(int dir)
{
	vector<Widget *> f;
	for (size_t i = 0; i < widgets.size(); i++)
		if (widgets[i]->focusable() && widgets[i]->shown)
			f.push_back(widgets[i]);
	if (f.empty()) {
		set_focus(0);
		return;
	}
	int at = -1;
	for (size_t i = 0; i < f.size(); i++)
		if (f[i] == focus)
			at = i;
	int n = f.size();
	at = at < 0 ? (dir > 0 ? 0 : n - 1) : (at + dir + n) % n;
	set_focus(f[at]);
	Field *fl = dynamic_cast<Field *>(f[at]);
	if (fl)
		fl->select_all();
}

Widget *Window::at(int x, int y)
{
	for (size_t i = widgets.size(); i-- > 0;) {
		Widget *k = widgets[i];
		if (k->shown && k->r.in(x, y))
			return k;
	}
	return 0;
}

void Window::resized(int nw, int nh)
{
	int dw = nw - w, dh = nh - h;
	for (size_t i = 0; i < widgets.size(); i++) {
		Widget *x = widgets[i];
		Rect r = x->r;
		if ((x->anchor & A_LEFT) && (x->anchor & A_RIGHT)) r.w += dw;
		else if (x->anchor & A_RIGHT) r.x += dw;
		if ((x->anchor & A_TOP) && (x->anchor & A_BOTTOM)) r.h += dh;
		else if (x->anchor & A_BOTTOM) r.y += dh;
		if (r.x != x->r.x || r.y != x->r.y || r.w != x->r.w || r.h != x->r.h) {
			x->r = r;
			x->moved();
		}
	}
	w = nw;
	h = nh;
	if (on_size)
		on_size(nw, nh);
	dirty_all();
}

static KeyEv parse_key(const char *k, int n, int *used)
{
	KeyEv e;
	e.key = K_NONE;
	e.c = 0;
	e.mods = nug_mods();
	e.raw = k;
	e.n = n;
	*used = 1;
	unsigned char c = k[0];
	if (c == 033 && n >= 3 && k[1] == '[') {
		*used = 3;
		switch (k[2]) {
		case 'A': e.key = K_UP; break;
		case 'B': e.key = K_DOWN; break;
		case 'C': e.key = K_RIGHT; break;
		case 'D': e.key = K_LEFT; break;
		case 'H': e.key = K_HOME; break;
		case 'F': e.key = K_END; break;
		default:
			if (k[2] >= '1' && k[2] <= '6' && n >= 4 && k[3] == '~') {
				*used = 4;
				e.key = k[2] == '1' ? K_HOME : k[2] == '4' ? K_END : k[2] == '5' ? K_PGUP :
					k[2] == '6' ? K_PGDN : k[2] == '3' ? K_DELETE : K_NONE;
			}
		}
	} else if (c == 033 && n >= 2) {	// (Escape before a key: Command's, the SE/30's console)
		*used = 2;
		e.key = K_CMD;
		e.c = k[1];
	} else if (c == 033)
		e.key = K_ESCAPE;
	else if (c == '\r' || c == '\n')
		e.key = K_RETURN;
	else if (c == '\t')
		e.key = K_TAB;
	else if (c == 127 || c == 8)
		e.key = K_BACKSPACE;
	else if (c < 32) {
		e.key = K_CMD;
		e.c = c + '@';
	} else {
		e.key = K_CHAR;
		e.c = c;
		int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
		*used = len <= n ? len : n;
	}
	e.n = *used;
	return e;
}

void Window::handle(const struct nug_event &e)
{
	switch (e.type) {
	case NUG_DOWN: {
		if (overlay) {
			grab = overlay;
			overlay->down(e.x, e.y, e.clicks);
			break;
		}
		Widget *x = at(e.x, e.y);
		grab = 0;
		if (x && x->enabled && x->down(e.x, e.y, e.clicks))
			grab = x;
		break;
	}
	case NUG_DRAG:
		if (grab)
			grab->drag(e.x, e.y);
		break;
	case NUG_MOVE:
		if (Popup *p = dynamic_cast<Popup *>(overlay))
			p->hover(e.x, e.y);
		break;
	case NUG_UP:
		if (grab) {
			Widget *g = grab;
			grab = 0;
			g->up(e.x, e.y);
		}
		break;
	case NUG_KEY:
		for (int i = 0; i < e.n;) {
			int used;
			KeyEv k = parse_key(e.key + i, e.n - i, &used);
			i += used;
			if (focus && focus->enabled && focus->shown && focus->key(k))
				continue;
			if (on_key && on_key(k))
				continue;
			if (k.key == K_TAB) {
				focus_next(k.mods & NUG_MOD_SHIFT ? -1 : 1);
				continue;
			}
			if (k.key == K_RETURN && def) {
				def->push();
				continue;
			}
			if ((k.key == K_ESCAPE || (k.key == K_CMD && k.c == '.')) && cancel) {
				cancel->push();
				continue;
			}
		}
		break;
	case NUG_SIZE:
		resized(e.x, e.y);
		break;
	case NUG_CLOSED:
		if (!on_close || on_close() || e.x != 1)	// (x 1: asked; else it's gone)
			close();
		break;
	}
}

// ---- App ----

App &App::get()
{
	static App a;
	return a;
}

App::App() : front(0), quitting(false), next_id_(1), next_timer_(1) {}

bool App::init(const string &name)
{
	(void)name;
	return nug_init() == 0;
}

int App::menu(const string &title) { return nug_menu(title.c_str()); }

int App::item(int m, const string &label, char key, std::function<void()> f)
{
	int id = label == "-" ? 0 : next_id_++;
	nug_item(m, label.c_str(), id, key);
	if (id)
		items_.push_back(Item{ id, m, f });
	return id;
}

int App::menus() const { return nug_menus(); }

void App::menus_keep(int n)
{
	for (size_t i = 0; i < items_.size();)
		if (items_[i].menu >= n)
			items_.erase(items_.begin() + i);
		else
			i++;
	nug_menus_keep(n);
}

void App::enable(int id, bool on) { nug_item_enable(id, on); }
void App::check(int id, bool on) { nug_item_check(id, on); }

void App::watch(int fd, std::function<void()> f)
{
	unwatch(fd);
	fds_.push_back(Fd{ fd, f });
}

void App::unwatch(int fd)
{
	for (size_t i = 0; i < fds_.size(); i++)
		if (fds_[i].fd == fd) {
			fds_.erase(fds_.begin() + i);
			return;
		}
}

int App::after(int ms, std::function<void()> f)
{
	int id = next_timer_++;
	timers_.push_back(Timer{ id, now_ms() + ms, f });
	return id;
}

void App::cancel(int t)
{
	for (size_t i = 0; i < timers_.size(); i++)
		if (timers_[i].id == t) {
			timers_.erase(timers_.begin() + i);
			return;
		}
}

Window *App::win_of(int id)
{
	for (size_t i = 0; i < windows.size(); i++)
		if (windows[i]->id == id)
			return windows[i];
	return 0;
}

void App::edit_menu()
{
	static const int ids[] = { NUG_MUNDO, NUG_MCUT, NUG_MCOPY, NUG_MPASTE, NUG_MCLEAR, NUG_MSELALL };
	Window *w = front;
	for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; i++)
		nug_item_enable(ids[i], w && w->focus && w->focus->can_edit(ids[i]));
}

// (the desktop's events logged: NUGUI_TRACE to stderr, or, on a machine
// with no terminal to see it, /hd/nugui-trace there to /hd/nugui-trace.log)
static FILE *trace_file()
{
	static int made;
	static FILE *f;
	if (!made) {
		made = 1;
		if (getenv("NUGUI_TRACE"))
			f = stderr;
		else if (access("/hd/nugui-trace", F_OK) == 0 && (f = fopen("/hd/nugui-trace.log", "a")))
			setvbuf(f, NULL, _IOLBF, 0);
	}
	return f;
}

void App::dispatch(const struct nug_event &e)
{
	Window *w = win_of(e.win);
	if (FILE *tf = trace_file())
		fprintf(tf, "nugui: event %d win %d %d,%d clicks %d n %d (grab %s)\n", e.type, e.win, e.x, e.y,
			e.clicks, e.n, w && w->grab ? "yes" : "no");
	if (e.type == NUG_MENU) {
		if (e.x == NUG_MQUIT) {
			if (on_quit)
				on_quit();
			else
				quit();
			return;
		}
		if (e.x == NUG_MCLOSE) {
			Window *f = w ? w : front;
			if (f && (!f->on_close || f->on_close()))
				f->close();
			return;
		}
		if (e.x >= NUG_MUNDO && e.x <= NUG_MSELALL) {
			Window *f = w ? w : front;
			if (f && f->focus)
				f->focus->edit(e.x);
			return;
		}
		for (size_t i = 0; i < items_.size(); i++)
			if (items_[i].id == e.x) {
				std::function<void()> f = items_[i].f;
				if (f)
					f();
				return;
			}
		return;
	}
	if (!w)
		return;
	if (e.type == NUG_DOWN || e.type == NUG_KEY)
		front = w;
	// (a modal window: the others' presses and keys refused)
	for (size_t i = 0; i < windows.size(); i++)
		if (windows[i]->modal && windows[i] != w && !windows[i]->closed &&
		    (e.type == NUG_DOWN || e.type == NUG_KEY)) {
			nug_beep();
			return;
		}
	w->handle(e);
}

void App::wait_once()
{
	for (size_t i = 0; i < windows.size(); i++)
		windows[i]->paint();
	if (on_menus)
		on_menus();
	edit_menu();
	nug_show();
	// (the desktop's events first, any already read)
	struct nug_event e;
	while (nug_queued()) {
		if (nug_event(&e, 0) < 0) {
			quitting = true;
			return;
		}
		if (e.type != NUG_NONE)
			dispatch(e);
	}
	for (size_t i = 0; i < windows.size(); i++)
		windows[i]->paint();
	nug_wait_ready();
	// (the drawing sent may have read the desktop's next words into the
	// SDK's buffer, not left them in the pipe: looked for again, else the
	// wait below never ends -- a second window's first drawing did it)
	if (nug_queued())
		return;
	fd_set rd;
	FD_ZERO(&rd);
	int mx = nug_fd();
	FD_SET(nug_fd(), &rd);
	for (size_t i = 0; i < fds_.size(); i++) {
		FD_SET(fds_[i].fd, &rd);
		if (fds_[i].fd > mx)
			mx = fds_[i].fd;
	}
	long long soon = -1, t = now_ms();
	for (size_t i = 0; i < timers_.size(); i++)
		if (soon < 0 || timers_[i].at < soon)
			soon = timers_[i].at;
	struct timeval tv, *tp = &tv;
	long long d = soon >= 0 ? soon - t : 500;
	if (d > 500)			// (never long: a word read by the SDK meanwhile looked for)
		d = 500;
	if (d < 0)
		d = 0;
	tv.tv_sec = d / 1000;
	tv.tv_usec = (d % 1000) * 1000;
	static int trace = -1;
	if (trace < 0)
		trace = getenv("NUGUI_TRACE") != NULL;
	if (trace)
		fprintf(stderr, "nugui: wait (%d fds, %lld ms)\n", (int)fds_.size(), d);
	int r = select(mx + 1, &rd, 0, 0, tp);
	if (trace)
		fprintf(stderr, "nugui: woke %d (desktop %d)\n", r, r > 0 && FD_ISSET(nug_fd(), &rd));
	if (r < 0 && errno != EINTR) {
		quitting = true;
		return;
	}
	if (r > 0 && FD_ISSET(nug_fd(), &rd)) {
		int k = nug_event(&e, 0);
		if (k < 0) {
			quitting = true;
			return;
		}
		if (k > 0 && e.type != NUG_NONE)
			dispatch(e);
	}
	if (r > 0) {
		vector<Fd> f = fds_;
		for (size_t i = 0; i < f.size(); i++)
			if (FD_ISSET(f[i].fd, &rd) && f[i].f)
				f[i].f();
	}
	t = now_ms();
	for (size_t i = 0; i < timers_.size();)
		if (timers_[i].at <= t) {
			std::function<void()> f = timers_[i].f;
			timers_.erase(timers_.begin() + i);
			if (f)
				f();
			i = 0;
		} else
			i++;
}

void App::run()
{
	while (!quitting) {
		wait_once();
		bool any = false;
		for (size_t i = 0; i < windows.size(); i++)
			any |= !windows[i]->closed;
		if (!any)
			break;
	}
}

void App::run_until(std::function<bool()> done)
{
	while (!done() && !quitting)
		wait_once();
}

// ---- alerts ----

// a window of words and buttons, shown till one's pushed: 1 the default
// (the rightmost), 2 the other, 0 Escape or the close box
vector<string> wrap_text(const string &msg, int tw)
{
	vector<string> lines;
	size_t i = 0;
	const string &c = msg;
	while (i <= c.size()) {
		size_t e = c.find('\n', i);
		string para = c.substr(i, e == string::npos ? string::npos : e - i);
		while (text_w(para) > tw) {
			size_t cut = para.size();
			while (cut > 0 && (text_w(para.substr(0, cut)) > tw || (cut < para.size() && para[cut] != ' ')))
				cut--;
			if (cut == 0) {
				cut = para.size() - 1;
				while (cut > 1 && text_w(para.substr(0, cut)) > tw)
					cut--;
			}
			lines.push_back(para.substr(0, cut));
			para = para.substr(cut < para.size() && para[cut] == ' ' ? cut + 1 : cut);
		}
		lines.push_back(para);
		if (e == string::npos)
			break;
		i = e + 1;
	}
	return lines;
}

static int ask_box(const string &msg, const string &b0, const string &b1, string *value,
		   const string &b2 = "")
{
	int W = 340, tw = W - 32;
	vector<string> lines = wrap_text(msg, tw);
	int lh = font_h() + 2, th = lines.size() * lh;
	int H = 16 + th + (value ? 30 : 0) + 16 + 28 + 10;
	Window *w = new Window(W, H, "");
	for (size_t k = 0; k < lines.size(); k++)
		new Label(w, 16, 16 + k * lh, tw, lh, lines[k]);
	Field *f = 0;
	if (value) {
		f = new Field(w, 16, 16 + th + 8, W - 32, 20, 512);
		f->set(*value);
	}
	int result = -1;
	int bw1 = Button::width_for(b1);
	Button *d = new Button(w, W - 16 - bw1 - 4, H - 14 - 24, bw1, 20, b1, true);
	d->on_click = [&result] { result = 1; };
	if (!b0.empty()) {
		int bw0 = Button::width_for(b0);
		Button *c0 = new Button(w, d->r.x - 4 - 12 - bw0, H - 14 - 24, bw0, 20, b0);
		c0->on_click = [&result] { result = 0; };
		w->cancel = c0;
	} else
		w->cancel = d;
	if (!b2.empty()) {		// (the third: at the left, "Don't Save")
		Button *c2 = new Button(w, 16, H - 14 - 24, Button::width_for(b2), 20, b2);
		c2->on_click = [&result] { result = 2; };
	}
	w->on_close = [&result] { result = 0; return true; };
	w->modal = true;
	if (f) {
		w->set_focus(f);
		f->select_all();
	}
	App &a = App::get();
	a.run_until([&] { return result >= 0 || w->closed; });
	if (result < 0)
		result = 0;
	if (value && f && result == 1)
		*value = f->value();
	w->close();
	delete w;
	return result;
}

// ---- choose_file ----

bool choose_file(const string &prompt, string &path, const string &ok)
{
	struct Ent { string name; bool dir; long long size; };
	vector<Ent> ents;
	vector<string> up;		// (the pop-up's: the folder, then those it's in)
	struct stat st;
	string dir = path;
	if (dir.empty() || stat(dir.c_str(), &st) != 0)
		dir = stat("/hd", &st) == 0 ? "/hd" : "/";
	else if (!S_ISDIR(st.st_mode)) {
		dir = dir.substr(0, dir.rfind('/'));
		if (dir.empty())
			dir = "/";
	}
	int W = 380, H = 270;
	Window *w = new Window(W, H, "");
	w->modal = true;
	new Label(w, 14, 10, W - 28, 16, prompt);
	Popup *where = new Popup(w, 14, 30, W - 28, 20);
	List *l = new List(w, 14, 56, W - 28, H - 56 - 46);
	l->cols = { { W - 28 - 16 - 8 - 80, -1 }, { 76, 1 } };
	l->count = [&ents] { return (int)ents.size(); };
	l->cell = [&ents](int r, int c) -> string {
		const Ent &e = ents[r];
		if (c == 0)
			return e.name;
		if (e.dir)
			return "folder";
		char b[32];
		if (e.size < 1024)
			snprintf(b, sizeof b, "%lld bytes", e.size);
		else if (e.size < 1048576)
			snprintf(b, sizeof b, "%lld KB", (e.size + 512) / 1024);
		else
			snprintf(b, sizeof b, "%.1f MB", e.size / 1048576.0);
		return b;
	};
	l->bold = [&ents](int r) { return ents[r].dir; };
	int bw = Button::width_for(ok);
	Button *open = new Button(w, W - 14 - bw - 4, H - 14 - 22, bw, 20, ok, true);
	Button *cancel = new Button(w, open->r.x - 16 - 66, H - 14 - 22, 66, 20, "Cancel");
	w->cancel = cancel;
	int result = -1;
	std::function<void(const string &)> load = [&](const string &d) {
		dir = d;
		ents.clear();
		if (DIR *dp = opendir(d.c_str())) {
			while (struct dirent *de = readdir(dp)) {
				if (de->d_name[0] == '.')
					continue;
				string full = (d == "/" ? "" : d) + "/" + de->d_name;
				struct stat s2;
				if (stat(full.c_str(), &s2) != 0)
					continue;
				ents.push_back(Ent{ de->d_name, S_ISDIR(s2.st_mode) != 0, (long long)s2.st_size });
			}
			closedir(dp);
		}
		std::sort(ents.begin(), ents.end(), [](const Ent &a, const Ent &b) {
			if (a.dir != b.dir)
				return a.dir;
			return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
		});
		up.clear();
		vector<string> names;
		for (string p = d;;) {
			up.push_back(p);
			string n = p == "/" ? "/" : p == "/hd" ? "Nugget HD" : p.substr(p.rfind('/') + 1);
			names.push_back(n);
			if (p == "/")
				break;
			p = p.substr(0, p.rfind('/'));
			if (p.empty())
				p = "/";
		}
		where->set_items(names, 0);
		l->sel.clear();
		l->cur = -1;
		l->top = 0;
		l->changed();
		if (!ents.empty())
			l->select(0);
	};
	auto pick = [&](int r) {
		if (r < 0 || r >= (int)ents.size())
			return;
		string full = (dir == "/" ? "" : dir) + "/" + ents[r].name;
		if (ents[r].dir)
			load(full);
		else {
			path = full;
			result = 1;
		}
	};
	where->on_change = [&] {
		int v = where->value;
		if (v > 0 && v < (int)up.size())
			load(up[v]);
	};
	l->on_open = pick;
	open->on_click = [&] { pick(l->cur); };
	cancel->on_click = [&] { result = 0; };
	w->on_close = [&] { result = 0; return true; };
	load(dir);
	w->set_focus(l);
	App::get().run_until([&] { return result >= 0 || w->closed; });
	w->close();
	delete w;
	return result == 1;
}

void alert(const string &msg) { ask_box(msg, "", "OK", 0); }
int choose(const string &msg, const string &other, const string &cancel, const string &ok)
{
	return ask_box(msg, cancel, ok, 0, other);
}
bool ask(const string &msg, const string &cancel, const string &ok) { return ask_box(msg, cancel, ok, 0) == 1; }
bool input(const string &prompt, string &value, const string &ok)
{
	return ask_box(prompt, "Cancel", ok, &value) == 1;
}

}  // namespace nui
