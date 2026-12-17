// widgets.cxx: VisualLua's controls as nugui widgets (widgets.h)
#include "widgets.h"

namespace vl {

// ---- ItemList ----

ItemList::ItemList(Window *w, int x, int y, int ww, int hh) : List(w, x, y, ww, hh)
{
	count = [this] { return (int)items.size(); };
	cell = [this](int r, int) { return r < (int)items.size() ? items[r] : string(); };
}

void ItemList::set_items(const vector<string> &v)
{
	items = v;
	sel.clear();
	cur = -1;
	if (top > (int)items.size())
		top = 0;
	changed();
}

// ---- Canvas ----

Canvas::Canvas(Window *w, int x, int y, int ww, int hh) : Widget(w, x, y, ww, hh) {}

Rect Canvas::op_rect(const Op &o) const
{
	if (o.k == 't') {
		int w = text_w(o.t, o.pat != 0);
		return Rect(r.x + o.x0, r.y + o.y0, w + 2, font_h() + 1);
	}
	return Rect(r.x + o.x0, r.y + o.y0, o.x1 - o.x0, o.y1 - o.y0);
}

void Canvas::add(const Op &o)
{
	// (a fill hides all wholly under it: those forgotten -- a game's
	// moves, each a fill over the last, kept the list short)
	if (o.k == 'f' && (o.x1 - o.x0) * (o.y1 - o.y0) >= 16) {	// (a line's runs, thin: not worth the look)
		Rect f = op_rect(o);
		size_t j = 0;
		for (size_t i = 0; i < ops.size(); i++) {
			Rect q = op_rect(ops[i]);
			if (!(q.x >= f.x && q.y >= f.y && q.x1() <= f.x1() && q.y1() <= f.y1()))
				ops[j++] = ops[i];
		}
		ops.resize(j);
	}
	if (ops.size() >= 6000)		// (the oldest forgotten: Cls starts afresh)
		ops.erase(ops.begin(), ops.begin() + 1000);
	ops.push_back(o);
	// (drawn now, on what's there, alone -- each is opaque and on top: not
	// its part cleared and all under it drawn again, each line of a sketch.
	// A part already to be drawn again: with that, as before)
	Rect q = op_rect(o).cut(r);
	if (q.empty() || !win || !shown || win->closed)
		return;
	for (const Rect &t : win->todo)
		if (!t.cut(Rect(q.x - 1, q.y - 1, q.w + 2, q.h + 2)).empty()) {
			redraw(q);
			return;
		}
	nug_clip(win->id, r.x + 1, r.y + 1, r.x1() - 1, r.y1() - 1);	// (inside its frame)
	draw_op(o, q);
	nug_clip_off();
}

void Canvas::draw_op(const Op &o, const Rect &q)
{
	if (o.k == 'f')
		Widget::fill(q.x, q.y, q.x1(), q.y1(), o.pat);
	else if (o.k == 'r')
		frame(r.x + o.x0, r.y + o.y0, r.x + o.x1, r.y + o.y1);
	else if (r.y + o.y0 + font_h() <= r.y1())	// (text isn't cut: kept inside)
		text(r.x + o.x0, r.y + o.y0, o.t, NUG_TEXT_BLACK, o.pat != 0);
}

void Canvas::cls()
{
	ops.clear();
	redraw();
}

void Canvas::fill_box(int x0, int y0, int x1, int y1, int pat)
{
	if (x1 < x0) std::swap(x0, x1);
	if (y1 < y0) std::swap(y0, y1);
	if (x1 <= x0 || y1 <= y0)
		return;
	Op o = { 'f', (short)x0, (short)y0, (short)x1, (short)y1, pat, "" };
	add(o);
}

// a line: the runs of it along its longer way, each one fill
void Canvas::line(int x0, int y0, int x1, int y1)
{
	int dx = abs(x1 - x0), dy = abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
	if (dx == 0 || dy == 0) {
		fill_box(std::min(x0, x1), std::min(y0, y1), std::max(x0, x1) + 1, std::max(y0, y1) + 1, NUG_BLACK);
		return;
	}
	int err = dx - dy, rx = x0, ry = y0;
	for (;;) {
		bool last = x0 == x1 && y0 == y1;
		int e2 = 2 * err, nx = x0, ny = y0;
		if (!last) {
			if (e2 > -dy) { err -= dy; nx += sx; }
			if (e2 < dx) { err += dx; ny += sy; }
		}
		// (a run ends where the line steps across: drawn as one fill)
		if (last || (dx >= dy ? ny != y0 : nx != x0)) {
			fill_box(std::min(rx, x0), std::min(ry, y0), std::max(rx, x0) + 1, std::max(ry, y0) + 1, NUG_BLACK);
			rx = nx;
			ry = ny;
		}
		if (last)
			break;
		x0 = nx;
		y0 = ny;
	}
}

void Canvas::box(int x0, int y0, int x1, int y1)
{
	if (x1 < x0) std::swap(x0, x1);
	if (y1 < y0) std::swap(y0, y1);
	Op o = { 'r', (short)x0, (short)y0, (short)(x1 + 1), (short)(y1 + 1), 0, "" };
	add(o);
}

void Canvas::print(int x, int y, const string &t, bool bold)
{
	Op o = { 't', (short)x, (short)y, 0, 0, bold ? 1 : 0, t };
	add(o);
}

void Canvas::draw(const Rect &part)
{
	Widget::fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
	for (const Op &o : ops) {
		Rect q = op_rect(o).cut(r);
		if (q.cut(part).empty())
			continue;
		draw_op(o, q);
	}
	frame(r.x, r.y, r.x1(), r.y1());
	if (!label.empty())
		text_in(r, label, 0, NUG_TEXT_BLACK);
}

bool Canvas::down(int x, int y, int) { if (on_down) on_down(x - r.x, y - r.y); return true; }
void Canvas::drag(int x, int y) { if (on_drag) on_drag(x - r.x, y - r.y); }
void Canvas::up(int x, int y) { if (on_up) on_up(x - r.x, y - r.y); }

// ---- the timer's icon: a stopwatch ----

void TimerIcon::draw(const Rect &)
{
	static const unsigned short sw[16] = {
		0x03C0, 0x0180, 0x07E0, 0x1818, 0x2184, 0x2184, 0x4182, 0x4182,
		0x41F2, 0x4002, 0x4002, 0x2004, 0x2004, 0x1818, 0x07E0, 0x0000 };
	Widget::fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
	frame(r.x, r.y, r.x1(), r.y1());
	bits(r.x + 4, r.y + 4, 16, 16, pic ? pic : sw);
}

// ---- made from a project's control ----

static int align_of(const string &a) { return a == "center" ? 0 : a == "right" ? 1 : -1; }

Widget *make_widget(Window *w, const Ctl &c, bool design)
{
	int x = c.geti("Left"), y = c.geti("Top"), ww = c.geti("Width"), hh = c.geti("Height");
	Widget *k = 0;
	switch (c.type) {
	case T_LABEL: k = new ClickLabel(w, x, y, ww, hh); break;
	case T_BUTTON: k = new Button(w, x, y, ww, hh, ""); break;
	case T_TEXTBOX: k = new Field(w, x, y, ww, hh, 2048); break;
	case T_CHECKBOX: k = new Check(w, x, y, ww, hh, ""); break;
	case T_COMBOBOX: k = new Popup(w, x, y, ww, hh); break;
	case T_LISTBOX: k = new ItemList(w, x, y, ww, hh); break;
	case T_TEXTAREA: k = new TextEdit(w, x, y, ww, hh); break;
	case T_CANVAS: k = new Canvas(w, x, y, ww, hh); break;
	case T_TIMER:
		if (!design)
			return 0;
		k = new TimerIcon(w, x, y);
		break;
	case T_WEB: {		// (a globe)
		static const unsigned short globe[16] = {
			0x07E0, 0x1998, 0x2244, 0x4422, 0x4422, 0xFFFF, 0x8421, 0x8421,
			0x8421, 0x8421, 0xFFFF, 0x4422, 0x4422, 0x2244, 0x1998, 0x07E0 };
		if (!design)
			return 0;
		k = new TimerIcon(w, x, y, globe);
		break;
	}
	default: return 0;
	}
	apply(k, c, design);
	return k;
}

void apply(Widget *k, const Ctl &c, bool design)
{
	Rect r(c.geti("Left"), c.geti("Top"), c.geti("Width"), c.geti("Height"));
	if (unseen(c.type))
		r = Rect(r.x, r.y, 24, 24);
	if (r.x != k->r.x || r.y != k->r.y || r.w != k->r.w || r.h != k->r.h)
		move_widget(k, r);
	switch (c.type) {
	case T_LABEL: {
		Label *l = (Label *)k;
		l->align = align_of(c.get("Align"));
		l->bold = c.getb("Bold");
		l->t = c.get("Caption");
		if (design && l->t.empty())	// (else not seen at all: its name instead)
			l->t = "(" + c.name() + ")";
		break;
	}
	case T_BUTTON: {
		Button *b = (Button *)k;
		b->t = c.get("Caption");
		b->def = c.getb("Default");
		if (b->def && !design)
			k->win->def = b;
		break;
	}
	case T_TEXTBOX: {
		Field *f = (Field *)k;
		f->secret = c.getb("Password");
		f->set(c.get("Text"));
		break;
	}
	case T_CHECKBOX: {
		Check *ch = (Check *)k;
		ch->t = c.get("Caption");
		ch->on = c.getb("Value");
		break;
	}
	case T_COMBOBOX: {
		Popup *p = (Popup *)k;
		p->set_items(split_items(c.get("Items")), c.geti("ListIndex") - 1);	// (1 the first: Lua's way)
		break;
	}
	case T_LISTBOX: {
		ItemList *l = (ItemList *)k;
		l->set_items(split_items(c.get("Items")));
		int i = c.geti("ListIndex") - 1;
		if (i >= 0 && i < (int)l->items.size())
			l->select(i);
		break;
	}
	case T_TEXTAREA:
		((TextEdit *)k)->set(c.get("Text"));
		break;
	case T_CANVAS:
		((Canvas *)k)->label = design ? c.name() : "";
		break;
	}
	if (!unseen(c.type)) {
		enable_widget(k, design || c.getb("Enabled"));
		show_widget(k, design || c.getb("Visible"));
	}
	k->redraw();
}

Scroll *scroll_of(Widget *x)
{
	if (List *l = dynamic_cast<List *>(x))
		return l->sb;
	if (TextEdit *t = dynamic_cast<TextEdit *>(x))
		return t->sb;
	if (TextView *v = dynamic_cast<TextView *>(x))
		return v->sb;
	return 0;
}

void move_widget(Widget *x, const Rect &r)
{
	Rect was = x->r;
	Button *b = dynamic_cast<Button *>(x);
	if (b && b->def)		// (its ring, 4 pixels around)
		was = Rect(was.x - 4, was.y - 4, was.w + 8, was.h + 8);
	if (x->win)
		x->win->dirty(was);
	x->r = r;
	x->moved();
	if (b && b->def && x->win)
		x->win->dirty(Rect(r.x - 4, r.y - 4, r.w + 8, r.h + 8));
	x->redraw();
}

void show_widget(Widget *x, bool on)
{
	x->show(on);
	if (Scroll *s = scroll_of(x))
		s->show(on);
}

void enable_widget(Widget *x, bool on)
{
	x->enable(on);
	if (Scroll *s = scroll_of(x))
		s->enable(on);
}

}  // namespace vl
