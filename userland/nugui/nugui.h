//
// nugui.h: windows of controls for the desktop's apps on the 68030 Macs
// (the SE/30; the NeXT with -DNEXT) -- C++ on the SDK (nugapp.h), drawn as the
// desktop draws its own: Chicago, rounded buttons with the default one
// ringed, the Mac's pop-up menus and check boxes, fields and lists in a
// black frame, scroll bars with arrows, a gray track and a white thumb,
// grayed controls dimmed. Not for the Plus: its apps stay C.
//
// The model: an App runs one loop -- the desktop's events, any fds it's
// given (a worker thread's pipe), timers -- and draws what's changed before
// each wait, a widget's part at a time (only what changed is drawn: a
// list's row, a field's text, never a window again for a key), all sent
// to the desktop in one batch (no round trips).
//
// Coordinates are a window's own. Every call is the app's main thread's.
//
#ifndef NUGUI_H
#define NUGUI_H

#include "nugapp.h"
#include <string>
#include <vector>
#include <functional>

namespace nui {

using std::string;
using std::vector;

struct Rect {
	int x, y, w, h;
	Rect(int x_ = 0, int y_ = 0, int w_ = 0, int h_ = 0) : x(x_), y(y_), w(w_), h(h_) {}
	bool in(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
	bool empty() const { return w <= 0 || h <= 0; }
	Rect cut(const Rect &o) const;		// (the part in both)
	Rect join(const Rect &o) const;		// (the box around both)
	int x1() const { return x + w; }
	int y1() const { return y + h; }
};

// how a widget follows its window's resize (NUG_GROW): its edges' anchors
enum { A_LEFT = 1, A_RIGHT = 2, A_TOP = 4, A_BOTTOM = 8,
       A_TL = A_LEFT | A_TOP, A_ALL = A_LEFT | A_RIGHT | A_TOP | A_BOTTOM };

// the keys as the SDK gives them, named
enum Key {
	K_NONE, K_CHAR, K_UP, K_DOWN, K_LEFT, K_RIGHT, K_HOME, K_END, K_PGUP, K_PGDN,
	K_RETURN, K_TAB, K_ESCAPE, K_BACKSPACE, K_DELETE, K_CMD	// (K_CMD: Command-c)
};
struct KeyEv {
	Key key;
	int c;			// (K_CHAR, K_CMD: the character)
	int mods;		// NUG_MOD_SHIFT and the rest
	const char *raw;	// (the SDK's bytes, for nugfield's nf_key)
	int n;
};

class Window;

// ---- drawing, in a window (UTF-8 drawn as the desktop's Chicago has it) ----

int text_w(const string &s, bool bold = false);
int font_h();			// (Chicago's)
int font_asc();
string to_chicago(const string &utf8);	// (the desktop's 8 bits: accents as Chicago has
					// them, the rest made plain)

class Widget {
public:
	Widget(Window *w, int x, int y, int ww, int hh);
	virtual ~Widget();
	Window *win;
	Rect r;
	int anchor;
	bool shown, enabled;
	virtual void draw(const Rect &part) = 0;	// (clipped to part, inside r)
	virtual bool down(int x, int y, int clicks) { (void)x; (void)y; (void)clicks; return false; }
	virtual void drag(int x, int y) { (void)x; (void)y; }
	virtual void up(int x, int y) { (void)x; (void)y; }
	virtual bool key(const KeyEv &k) { (void)k; return false; }
	virtual bool focusable() const { return false; }
	virtual void focused(bool on) { (void)on; }
	virtual void moved() {}				// (after r changed)
	virtual bool edit(int id) { (void)id; return false; }	// the Edit menu's: NUG_MCUT...
	virtual bool can_edit(int id) const { (void)id; return false; }
	virtual int pointer() const { return NUG_PTR_ARROW; }	// (its shape over it: NUG_PTR_...)
	virtual class Scroll *scroll_bar() const { return 0; }	// (its own, a widget beside it)
	void redraw();				// all of it
	void redraw(const Rect &part);		// a part (the window's terms)
	void enable(bool on);
	void show(bool on);
	bool has_focus() const;
	void take_focus();

	// the drawing (the window's terms)
	void fill(int x0, int y0, int x1, int y1, int pat);
	void frame(int x0, int y0, int x1, int y1);
	void text(int x, int y, const string &utf8, int color = NUG_TEXT_BLACK, bool bold = false);
	void text_in(const Rect &box, const string &utf8, int align, int color = NUG_TEXT_BLACK,
		     bool bold = false);	// (align -1 left, 0 middle, 1 right; cut short "...")
	void rrect(int x, int y, int w, int h);	// (the desktop's rounded frame)
	void bits(int x, int y, int w, int h, const unsigned short *b, int how = NUG_OR);
};

// a line of words
class Label : public Widget {
public:
	Label(Window *w, int x, int y, int ww, int hh, const string &t = "", int align = -1);
	string t;
	int align;
	bool bold;
	void set(const string &s);
	void draw(const Rect &part) override;
};

// a push button; def: the default one, ringed (Return pushes it) -- its r
// the button's own, the ring drawn 4 pixels around it
class Button : public Widget {
public:
	Button(Window *w, int x, int y, int ww, int hh, const string &t, bool def = false);
	string t;
	bool def, held, inside;
	std::function<void()> on_click;
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	void up(int x, int y) override;
	void push();			// (as if clicked: Return for the default)
	static int width_for(const string &t);	// (its label and room)
};

// a check box: 11 x 11, an X in it when on; its label to the right
class Check : public Widget {
public:
	Check(Window *w, int x, int y, int ww, int hh, const string &t, bool on = false);
	string t;
	bool on;
	std::function<void()> on_change;
	void set(bool v);
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
};

// a pop-up menu: the choice in a frame, a triangle at its right; pressed,
// its list laid over the window, the choice where it's let go
class Popup : public Widget {
public:
	Popup(Window *w, int x, int y, int ww, int hh);
	vector<string> items;
	int value;			// (-1: none)
	std::function<void()> on_change;
	bool every = false;		// (on_change for every choice, the same one too: a "go to")
	void set_items(const vector<string> &v, int sel = 0);
	void set(int v);
	string text() const { return value >= 0 && value < (int)items.size() ? items[value] : ""; }
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	void up(int x, int y) override;
	// (the list laid over the window while it's held)
	bool open;
	bool stuck = false, moved = false;	// (clicked, not dragged: open till a click picks)
	int hot, lx, ly, lw, lh, top, rows;
	Rect list_r() const { return Rect(lx, ly, lw, lh); }
	void draw_list(const Rect &part);
	void hover(int x, int y);	// (the pointer over its open list, the button up: lit)
	void close_list();
};

// a line of text to type in (nugfield's editing); secret: bullets shown
class Field : public Widget {
public:
	Field(Window *w, int x, int y, int ww, int hh, int cap = 256);
	~Field();
	struct nf f;
	char *buf;
	bool secret;
	string hint;			// (shown dimmed while it's empty, not typed in: "Search")
	std::function<void()> on_enter;	// (Return: else the window's default button)
	std::function<void()> on_change;
	string value() const { return string(f.s, f.len); }
	void set(const string &s);
	void select_all();
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	bool key(const KeyEv &k) override;
	bool focusable() const override { return enabled && shown; }
	void focused(bool on) override;
	bool edit(int id) override;
	bool can_edit(int id) const override;
private:
	int index_at(int x) const;
	string shown_text() const;	// (Chicago's, or bullets)
	int scroll;			// (the first shown)
};

// a vertical scroll bar: value 0..max, page rows a page; on_change as it moves
// a scroll bar: down the side, or across (made wider than it's tall: its
// arrows left and right). An arrow or the track held scrolls again and
// again -- after a moment, a line each 60 ms (a page each 120), paused while
// the pointer's off what was pressed.
class Scroll : public Widget {
public:
	Scroll(Window *w, int x, int y, int ww, int hh);
	~Scroll();
	int value, max, page;
	std::function<void()> on_change;
	void set(int v, int mx, int pg);	// (redrawn only if it changed)
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	void up(int x, int y) override;
private:
	int held;			// 0, 1 up/left, 2 down/right, 3 a page back, 4 on, 5 the thumb
	int grab, thumb_drawn;
	int px, py;			// (the pointer, while held)
	int rep_t;			// (the repeat's timer, 0 none)
	bool across() const { return r.w > r.h; }
	int thumb_y() const;		// (along it: x, across)
	void step(int d);
	void rep();
	bool over_held() const;
	Rect arrow_box(int which) const;
};

// tabs: a row of them at the top, each a page of widgets below in its frame
// (made before them, so drawn under them). add(page, w) puts a widget on a
// page, shown only while it's picked. A click on a tab picks it (the picked
// one taller, its name bold, open into its page); on_change after.
class Tabs : public Widget {
public:
	Tabs(Window *w, int x, int y, int ww, int hh, const vector<string> &names);
	int value;
	std::function<void()> on_change;
	Widget *add(int page, Widget *x);
	void set(int page);
	Rect page_r() const;		// (inside its frame: the page's room)
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	static int width_for(const vector<string> &names);	// (the room they take at their widest)
private:
	vector<string> names;
	vector<vector<Widget *> > pages;
	int tab_x(int i) const;
	int pad() const;
};

// a bar filling as something goes, 0 to 1 (only what's newly filled drawn)
class Progress : public Widget {
public:
	Progress(Window *w, int x, int y, int ww, int hh);
	double value;
	void set(double v);
	void draw(const Rect &part) override;
private:
	int px;			// (how much is drawn filled)
	int fill_px(double v) const;
};

// a divider between two panes, dragged to move them: up and down (made wider
// than it's tall) or left and right. A line follows the pointer; let go,
// on_moved(pos) -- pos where its top (or left) is asked to go, between lo
// and hi -- and the app lays its panes out again, this too.
class Splitter : public Widget {
public:
	Splitter(Window *w, int x, int y, int ww, int hh);
	int lo, hi;
	std::function<void(int pos)> on_moved;
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	void up(int x, int y) override;
	int pointer() const override { return r.w > r.h ? NUG_PTR_UPDOWN : NUG_PTR_LEFTRIGHT; }
private:
	int grab, at;		// (at: the line's place while it's dragged, -1 none)
	void line(int p);
	int clamp(int p) const { return p < lo ? lo : p > hi ? hi : p; }
};

// a list of rows in columns, in a frame, its scroll bar at the right: rows
// asked for as they're drawn (count, cell); one or many picked
struct Column {
	int w;			// (0: the rest of its line)
	int align;		// -1 left, 1 right
	int line = 0;		// (its line in the row: rows of two lines, row_h made for them)
};
class List : public Widget {
public:
	List(Window *w, int x, int y, int ww, int hh, bool multi = false);
	~List();			// (its scroll bar too)
	vector<Column> cols;
	std::function<int()> count;
	std::function<string(int row, int col)> cell;
	std::function<bool(int row)> bold;		// (a row's words bold)
	std::function<void()> on_select;		// (what's picked changed)
	std::function<void(int row)> on_open;		// (double click, Return, D)
	std::function<bool(const KeyEv &)> on_key;	// (first: the app's keys)
	bool multi;
	int cur;				// (the row with the caret: -1 none)
	vector<char> sel;
	int top;				// (the first shown)
	int row_h;
	void changed();				// (the rows aren't what they were: all drawn again)
	void changed_row(int row);
	void select(int row, bool only = true);
	bool picked(int row) const { return row >= 0 && row < (int)sel.size() && sel[row]; }
	vector<int> picked_rows() const;
	void make_visible(int row);
	int rows_shown() const;
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	bool key(const KeyEv &k) override;
	bool focusable() const override { return enabled && shown; }
	void focused(bool on) override;
	void moved() override;
	Scroll *sb;
	Scroll *scroll_bar() const override { return sb; }
private:
	int n() const { return count ? count() : 0; }
	void scroll_to(int t);
	void sync_sel();
	void draw_row(int i, const Rect &part);
	Rect row_rect(int i) const;
	int anchor_row;
};

// ---- text: shown (styled) and typed (an editor) ----

// read-only text in styles, wrapped to its width: paragraphs of spans
enum { S_BOLD = 1, S_LINK = 2, S_MONO = 4, S_QUOTE = 8 };
struct Span {
	string text;		// (UTF-8)
	int style;
	string link;		// (S_LINK: where it goes)
};
struct Para {
	vector<Span> spans;
	int indent;		// (pixels)
	int space;		// (pixels above it)
	int quote;		// (quoted this deep: a bar for each; S_QUOTE's at least 1)
	bool rule;		// (a line across instead)
	Para() : indent(0), space(0), quote(0), rule(false) {}
};
class TextView : public Widget {
public:
	TextView(Window *w, int x, int y, int ww, int hh);
	~TextView();
	void set(const vector<Para> &p);	// (to its top)
	void set_plain(const string &utf8);	// (paragraphs at its newlines)
	std::function<void(const string &link)> on_link;
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	bool key(const KeyEv &k) override;
	bool focusable() const override { return shown; }
	void moved() override;
	int top;			// (the first line shown)
	Scroll *sb;
	Scroll *scroll_bar() const override { return sb; }
private:
	struct Piece { int x; string text; int style; int link; };
	struct Line { vector<Piece> pieces; int h; bool rule; int quote; };
	vector<Para> paras;
	vector<string> links;
	vector<Line> lines;
	vector<int> line_y;		// (each line's top, from the text's)
	int laid_w;
	void layout();
	int lines_in(int from, int h) const;
	void scroll_to(int t);
	int line_at(int y) const;
};

// a multi-line text to type in, wrapped to its width (as NugEdit: only the
// rows that changed drawn again): UTF-8, its selection, the clipboard, Undo
class TextEdit : public Widget {
public:
	TextEdit(Window *w, int x, int y, int ww, int hh);
	~TextEdit();
	string text;
	std::function<void()> on_change;
	void set(const string &utf8);	// (the caret at its start, Undo forgotten)
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	bool key(const KeyEv &k) override;
	bool focusable() const override { return enabled && shown; }
	void focused(bool on) override;
	void moved() override;
	bool edit(int id) override;
	bool can_edit(int id) const override;
	bool can_undo() const { return !undo_.empty(); }
	void undo();
	void select(int a, int b);	// (bytes a to b picked, the caret at b, shown)
	void show_top(int pos);		// (the row with byte pos at the top: a function's start)
	void replace_range(int a, int b, const string &with);	// (as typed: Undo takes it back)
	int caret, anchor;
	Scroll *sb;
	Scroll *scroll_bar() const override { return sb; }
private:
	vector<int> starts;		// (each row's first byte)
	struct Shown { string t; int s0, s1; bool caret_on; int cx; bool valid; };
	vector<Shown> shown_;
	int top;
	int goal_x;			// (up and down keep to it)
	int laid_w;
	struct Undo { int at; string was, now; int caret; };
	vector<Undo> undo_;
	bool merging;
	void relayout();
	void refresh();			// (the rows that differ from what's shown)
	int row_of(int pos) const;
	int pos_at(int row, int x) const;
	int x_of(int row, int pos) const;
	void replace(int a, int b, const string &with, bool typing = false);
	void move_to(int pos, bool extend);
	void make_visible();
	int rows_shown() const;
	void scroll_to(int t);
	int prev_char(int p) const;
	int next_char(int p) const;
	void sel(int &a, int &b) const { a = anchor < caret ? anchor : caret; b = anchor < caret ? caret : anchor; }
	int clicks_, word_a, word_b;
};

// ---- windows ----

class App;

class Window {
public:
	Window(int w, int h, const string &title, int flags = 0, int x = -1, int y = -1);	// (x, y: where it opens)
	virtual ~Window();
	int id;
	int w, h;
	vector<Widget *> widgets;
	Widget *focus, *grab, *overlay;	// (grab: what has the button; overlay: drawn over all)
	Button *def, *cancel;
	std::function<bool()> on_close;	// (false: kept open)
	std::function<void(int, int)> on_size;
	std::function<bool(const KeyEv &)> on_key;	// (the keys no widget took)
	bool modal;
	void title(const string &t);
	void place(int x, int y);	// (the screen's terms: its content's top left)
	void close();
	void dirty(const Rect &r);	// (drawn before the next wait)
	void dirty_all();
	void paint();			// (what's dirty, drawn and sent)
	void focus_next(int dir);
	void set_focus(Widget *w);
	void handle(const struct nug_event &e);
	Widget *at(int x, int y);
	void resized(int nw, int nh);
	vector<Rect> todo;
	bool closed;
	bool moves;			// (made with NUG_MOVES: its moves wanted anyway)
private:
	vector<short> ptr_sent;		// (the pointer's shapes as the desktop has them)
	void pointers();
};

// the app: its windows, the loop, menus, fds and timers
class App {
public:
	static App &get();
	bool init(const string &name);
	vector<Window *> windows;
	Window *front;			// (the one the desktop last spoke of)
	// a menu of the app's: its items' ids from item(), each with what it does
	int menu(const string &title);
	int item(int menu, const string &label, char key, std::function<void()> f);
	void enable(int id, bool on);
	void check(int id, bool on);
	int menus() const;		// (how many there are: a mark to go back to)
	void menus_keep(int n);		// (the first n kept: those after gone, items and all)
	void watch(int fd, std::function<void()> readable);	// (a worker's pipe)
	void unwatch(int fd);
	int after(int ms, std::function<void()> f);		// a timer: its id
	void cancel(int timer);
	std::function<void()> on_menus;	// (before each wait: items turned on or off)
	std::function<void()> on_quit;	// (the app menu's Quit: else every window closed)
	void run();			// till quit()
	void run_until(std::function<bool()> done);	// (a modal window's own loop)
	void quit() { quitting = true; }
	void edit_menu();		// (the standard Edit items, the focused widget's)
	bool quitting;
	Window *win_of(int id);
private:
	App();
	void dispatch(const struct nug_event &e);
	void wait_once();
	struct Item { int id, menu; std::function<void()> f; };
	vector<Item> items_;
	int next_id_;
	struct Fd { int fd; std::function<void()> f; };
	vector<Fd> fds_;
	struct Timer { int id; long long at; std::function<void()> f; };
	vector<Timer> timers_;
	int next_timer_;
};

// ---- alerts, as the desktop's: words, then buttons at the bottom right ----

void alert(const string &msg);
bool ask(const string &msg, const string &cancel, const string &ok);	// true: ok
bool input(const string &prompt, string &value, const string &ok = "OK");	// false: cancelled
// three buttons (other at the left: "Don't Save"): 1 ok, 2 other, 0 cancel
int choose(const string &msg, const string &other, const string &cancel, const string &ok);
// a file picked from the disks' folders (as the Mac's Open): path, where it
// starts (a folder, or a file in it; "" Nugget HD), and what's picked --
// false: cancelled
bool choose_file(const string &prompt, string &path, const string &ok = "Open");

long long now_ms();
vector<string> wrap_text(const string &utf8, int width);	// (lines at its newlines, and where a line's too wide)

}  // namespace nui

#endif
