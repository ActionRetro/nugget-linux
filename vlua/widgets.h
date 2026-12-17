// widgets.h: VisualLua's controls as nugui widgets -- made from a project's
// control (the designer's and the running program's alike), and the ones
// nugui hasn't: a label that can be clicked, a list of items, a canvas to
// draw on, the timer's icon (seen only in the designer)
#ifndef VLUA_WIDGETS_H
#define VLUA_WIDGETS_H
#include "nugui.h"
#include "project.h"

namespace vl {

using namespace nui;

class ClickLabel : public Label {
public:
	ClickLabel(Window *w, int x, int y, int ww, int hh) : Label(w, x, y, ww, hh) {}
	std::function<void()> on_click;
	bool down(int, int, int) override { if (on_click) on_click(); return false; }
};

class ItemList : public List {
public:
	ItemList(Window *w, int x, int y, int ww, int hh);
	vector<string> items;
	void set_items(const vector<string> &v);
};

// a picture drawn by the program: what's drawn kept, drawn again as needed
class Canvas : public Widget {
public:
	Canvas(Window *w, int x, int y, int ww, int hh);
	string label;			// (the designer's: its name, gray)
	std::function<void(int x, int y)> on_down, on_drag, on_up;
	void cls();
	void fill_box(int x0, int y0, int x1, int y1, int pat);	// (the canvas's terms, x1 y1 past it)
	void line(int x0, int y0, int x1, int y1);
	void box(int x0, int y0, int x1, int y1);
	void print(int x, int y, const string &utf8, bool bold);
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	void up(int x, int y) override;
private:
	struct Op { char k; short x0, y0, x1, y1; int pat; string t; };
	vector<Op> ops;
	void add(const Op &o);
	void draw_op(const Op &o, const Rect &q);
	Rect op_rect(const Op &o) const;
};

class TimerIcon : public Widget {
public:
	TimerIcon(Window *w, int x, int y, const unsigned short *pic = 0) : Widget(w, x, y, 24, 24), pic(pic) {}
	const unsigned short *pic;	// (16 x 16; 0 the timer's stopwatch)
	void draw(const Rect &part) override;
};

// a control's widget, its properties applied (design: as the designer shows
// it -- a canvas labeled, a timer's icon; else as it runs, a timer none)
Widget *make_widget(Window *w, const Ctl &c, bool design);
void apply(Widget *x, const Ctl &c, bool design);
void move_widget(Widget *x, const Rect &r);	// (drawn again where it was and is)
void show_widget(Widget *x, bool on);		// (its scroll bar too)
void enable_widget(Widget *x, bool on);
Scroll *scroll_of(Widget *x);			// (a list's or a text area's)

}  // namespace vl

#endif
