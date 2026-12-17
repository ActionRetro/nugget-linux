// nugpy.cxx: nugui (the desktop's controls, C++) as plain C calls, for
// Python's ctypes (nug.py): a desktop app in Python. Each window and control
// is a handle; what happens to it (a click, a change) comes back through one
// callback, its handle and what kind of thing it was, which nug.py hands to
// the Python object's own function. Built as libnugpy.so (pkg/nugpy/
// make-nugpy.sh), with nugui and the SDK inside it.
#include "nugui.h"
#include <map>
#include <string>
#include <vector>
#include <stdlib.h>
#include <string.h>

using namespace nui;

extern "C" {

// kinds, as nug.py knows them
enum { K_WINDOW, K_LABEL, K_BUTTON, K_FIELD, K_CHECK, K_POPUP, K_LIST, K_VIEW, K_EDIT, K_PROGRESS };
// events, as nug.py knows them
enum { E_CLICK, E_CHANGE, E_ENTER, E_SELECT, E_OPEN, E_CLOSE, E_LINK };

typedef void (*np_cb)(void *handle, int event, const char *text);
typedef void (*np_tag_cb)(int tag);
static np_cb cb;
static np_tag_cb tag_cb;

static std::map<void *, int> kinds;
static std::map<void *, vector<string> > items;	// (a list's rows)
static string ret;					// (a string returned: copied by ctypes at once)

static void fire(void *h, int ev, const string &t = "")
{
	if (cb)
		cb(h, ev, t.c_str());
}

int np_init(const char *name, np_cb c, np_tag_cb t)
{
	cb = c;
	tag_cb = t;
	return App::get().init(name) ? 1 : 0;
}

void np_run(void) { App::get().run(); }
void np_about(const char *text) { nug_about(text); }
void np_help(const char *title, const char *text) { nug_help(title, text); }
int np_screen_w(void) { return nug_screen_w; }
int np_screen_h(void) { return nug_screen_h; }

// ---- windows ----

void *np_window(int w, int h, const char *title, int grow, int x, int y)
{
	Window *win = new Window(w, h, title, grow ? NUG_GROW : 0, x, y);
	kinds[win] = K_WINDOW;
	win->on_close = [win] {
		// (the Python object says; its close() then -- else it stays)
		fire(win, E_CLOSE);
		return false;
	};
	return win;
}

void np_window_close(void *h)
{
	Window *w = (Window *)h;
	if (!kinds.count(h) || w->closed)
		return;
	w->close();
	kinds.erase(h);
	App::get().after(0, [w] { delete w; });
}

void np_window_title(void *h, const char *t) { ((Window *)h)->title(t); }
int np_window_w(void *h) { return ((Window *)h)->w; }
int np_window_h(void *h) { return ((Window *)h)->h; }

// ---- the controls ----

static Widget *add(Widget *w, int kind)
{
	kinds[w] = kind;
	return w;
}

void *np_label(void *win, int x, int y, int w, int h, const char *t, int align)
{
	return add(new Label((Window *)win, x, y, w, h, t, align), K_LABEL);
}

void *np_button(void *win, int x, int y, int w, int h, const char *t, int def)
{
	Button *b = new Button((Window *)win, x, y, w, h, t, def != 0);
	b->on_click = [b] { fire(b, E_CLICK); };
	return add(b, K_BUTTON);
}

int np_button_width(const char *t) { return Button::width_for(t); }

void *np_field(void *win, int x, int y, int w, int h, int secret)
{
	Field *f = new Field((Window *)win, x, y, w, h, 1024);
	f->secret = secret != 0;
	f->on_change = [f] { fire(f, E_CHANGE); };
	f->on_enter = [f] { fire(f, E_ENTER); };
	return add(f, K_FIELD);
}

void *np_check(void *win, int x, int y, int w, int h, const char *t, int on)
{
	Check *c = new Check((Window *)win, x, y, w, h, t, on != 0);
	c->on_change = [c] { fire(c, E_CHANGE); };
	return add(c, K_CHECK);
}

void *np_popup(void *win, int x, int y, int w, int h)
{
	Popup *p = new Popup((Window *)win, x, y, w, h);
	p->on_change = [p] { fire(p, E_CHANGE); };
	return add(p, K_POPUP);
}

void *np_list(void *win, int x, int y, int w, int h)
{
	List *l = new List((Window *)win, x, y, w, h);
	items[l];
	l->count = [l] { return (int)items[l].size(); };
	l->cell = [l](int r, int) { return r < (int)items[l].size() ? items[l][r] : string(); };
	l->on_select = [l] { fire(l, E_SELECT); };
	l->on_open = [l](int) { fire(l, E_OPEN); };
	return add(l, K_LIST);
}

void *np_textview(void *win, int x, int y, int w, int h)
{
	TextView *v = new TextView((Window *)win, x, y, w, h);
	v->on_link = [v](const string &u) { fire(v, E_LINK, u); };
	return add(v, K_VIEW);
}

void *np_textedit(void *win, int x, int y, int w, int h)
{
	TextEdit *e = new TextEdit((Window *)win, x, y, w, h);
	e->on_change = [e] { fire(e, E_CHANGE); };
	return add(e, K_EDIT);
}

void *np_progress(void *win, int x, int y, int w, int h)
{
	return add(new Progress((Window *)win, x, y, w, h), K_PROGRESS);
}

// ---- their text, value, rows ----

void np_set_text(void *h, const char *t)
{
	switch (kinds.count(h) ? kinds[h] : -1) {
	case K_WINDOW: ((Window *)h)->title(t); break;
	case K_LABEL: ((Label *)h)->set(t); break;
	case K_BUTTON: ((Button *)h)->t = t; ((Button *)h)->redraw(); break;
	case K_FIELD: ((Field *)h)->set(t); break;
	case K_CHECK: ((Check *)h)->t = t; ((Check *)h)->redraw(); break;
	case K_VIEW: ((TextView *)h)->set_plain(t); break;
	case K_EDIT: ((TextEdit *)h)->set(t); break;
	}
}

const char *np_get_text(void *h)
{
	ret.clear();
	switch (kinds.count(h) ? kinds[h] : -1) {
	case K_LABEL: ret = ((Label *)h)->t; break;
	case K_BUTTON: ret = ((Button *)h)->t; break;
	case K_FIELD: ret = ((Field *)h)->value(); break;
	case K_CHECK: ret = ((Check *)h)->t; break;
	case K_EDIT: ret = ((TextEdit *)h)->text; break;
	case K_POPUP: {
		Popup *p = (Popup *)h;
		if (p->value >= 0 && p->value < (int)p->items.size())
			ret = p->items[p->value];
		break;
	}
	case K_LIST: {
		List *l = (List *)h;
		if (l->cur >= 0 && l->picked(l->cur) && l->cur < (int)items[l].size())
			ret = items[l][l->cur];
		break;
	}
	}
	return ret.c_str();
}

// (a check box: 1 or 0; a pop-up, a list: the row picked, -1 none; a progress
// bar: thousandths)
int np_get_value(void *h)
{
	switch (kinds.count(h) ? kinds[h] : -1) {
	case K_CHECK: return ((Check *)h)->on;
	case K_POPUP: return ((Popup *)h)->value;
	case K_LIST: {
		List *l = (List *)h;
		return l->cur >= 0 && l->picked(l->cur) ? l->cur : -1;
	}
	case K_PROGRESS: return (int)(((Progress *)h)->value * 1000);
	}
	return 0;
}

void np_set_value(void *h, int v)
{
	switch (kinds.count(h) ? kinds[h] : -1) {
	case K_CHECK: ((Check *)h)->set(v != 0); break;
	case K_POPUP: ((Popup *)h)->set(v); break;
	case K_LIST: {
		List *l = (List *)h;
		if (v >= 0)
			l->select(v);
		else {
			l->sel.clear();
			l->cur = -1;
			l->changed();
		}
		break;
	}
	case K_PROGRESS: ((Progress *)h)->set(v / 1000.0); break;
	}
}

void np_set_items(void *h, const char **v, int n)
{
	vector<string> s(v, v + n);
	switch (kinds.count(h) ? kinds[h] : -1) {
	case K_POPUP: ((Popup *)h)->set_items(s, n ? 0 : -1); break;
	case K_LIST: {
		List *l = (List *)h;
		items[l] = s;
		l->sel.clear();
		l->cur = -1;
		l->top = 0;
		l->changed();
		break;
	}
	}
}

// ---- any control ----

void np_enable(void *h, int on) { if (kinds.count(h) && kinds[h] != K_WINDOW) ((Widget *)h)->enable(on != 0); }
void np_show(void *h, int on) { if (kinds.count(h) && kinds[h] != K_WINDOW) ((Widget *)h)->show(on != 0); }
void np_focus(void *h) { if (kinds.count(h) && kinds[h] != K_WINDOW) ((Widget *)h)->take_focus(); }

void np_move(void *h, int x, int y, int w, int hh)
{
	if (!kinds.count(h) || kinds[h] == K_WINDOW)
		return;
	Widget *k = (Widget *)h;
	k->win->dirty(k->r);
	k->r = Rect(x, y, w, hh);
	k->moved();
	k->redraw();
}

// ---- menus, timers ----

int np_menu(const char *title) { return App::get().menu(title); }

int np_item(int menu, const char *label, int key, int tag)
{
	return App::get().item(menu, label, (char)key, [tag] { if (tag_cb) tag_cb(tag); });
}

void np_item_enable(int id, int on) { App::get().enable(id, on != 0); }
void np_item_check(int id, int on) { App::get().check(id, on != 0); }

int np_after(int ms, int tag)
{
	return App::get().after(ms, [tag] { if (tag_cb) tag_cb(tag); });
}

void np_cancel(int id) { App::get().cancel(id); }

// ---- alerts ----

void np_alert(const char *m) { alert(m); }
int np_ask(const char *m, const char *cancel, const char *ok) { return ask(m, cancel, ok) ? 1 : 0; }

const char *np_input(const char *prompt, const char *value, const char *ok, int *got)
{
	ret = value;
	*got = input(prompt, ret, ok) ? 1 : 0;
	return ret.c_str();
}

const char *np_choose_file(const char *prompt, const char *start, const char *ok, int *got)
{
	ret = start;
	*got = choose_file(prompt, ret, ok) ? 1 : 0;
	return ret.c_str();
}

}  // extern "C"
