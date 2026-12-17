// run.cxx: a VisualLua program running (run.h)
#include "run.h"
#include "web.h"
#include "lua.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vl {

static const char *END_MARK = "\x01" "end";	// (End(): not an error, the program's end)
static const char *CTL_META = "VisualLua.control";
#define LONG_MS 15000				// (a handler this long: an endless loop)

static Runner *the(lua_State *L)
{
	return *(Runner **)lua_getextraspace(L);
}

static bool testing() { return getenv("VLUA_TEST") != NULL; }

void say(const string &m)
{
	if (testing())
		fprintf(stderr, "alert: %s\n", m.c_str());
	else
		alert(m);
}

bool ask_yes(const string &m, const string &cancel, const string &ok)
{
	if (testing()) {
		fprintf(stderr, "ask: %s [%s]\n", m.c_str(), ok.c_str());
		return true;
	}
	return ask(m, cancel, ok);
}

bool ask_text(const string &p, string &v, const string &ok)
{
	if (testing()) {
		const char *a = getenv("VLUA_ANSWER");
		fprintf(stderr, "input: %s -> %s\n", p.c_str(), a ? a : "(cancel)");
		if (!a)
			return false;
		v = a;
		return true;
	}
	return input(p, v, ok);
}

int error_line(const string &m)
{
	if (m.compare(0, 5, "code:"))
		return 0;
	return atoi(m.c_str() + 5);
}

string error_text(const string &m)
{
	if (m.compare(0, 5, "code:"))
		return m;
	size_t c = m.find(": ", 5);
	return c == string::npos ? m : m.substr(c + 2);
}

// ---- the program's own words: MsgBox, Ask, InputBox, Beep, End, print ----

// (a long wait for the person: not counted against an endless loop's time)
static void waited(lua_State *L) { the(L)->started = now_ms(); }

static int l_msgbox(lua_State *L)
{
	string s = luaL_tolstring(L, 1, NULL);
	say(s);
	waited(L);
	return 0;
}

static int l_ask(lua_State *L)
{
	string s = luaL_tolstring(L, 1, NULL);
	const char *ok = luaL_optstring(L, 2, "OK"), *cancel = luaL_optstring(L, 3, "Cancel");
	bool r = ask_yes(s, cancel, ok);
	waited(L);
	lua_pushboolean(L, r);
	return 1;
}

static int l_inputbox(lua_State *L)
{
	string p = luaL_tolstring(L, 1, NULL);
	string v = luaL_optstring(L, 2, "");
	bool ok = ask_text(p, v);
	waited(L);
	if (ok)
		lua_pushstring(L, v.c_str());
	else
		lua_pushnil(L);
	return 1;
}

static int l_beep(lua_State *) { nug_beep(); return 0; }

static int l_end(lua_State *L)
{
	the(L)->stop();
	return luaL_error(L, "%s", END_MARK);
}

static int l_print(lua_State *L)
{
	string s;
	int n = lua_gettop(L);
	for (int i = 1; i <= n; i++) {
		size_t len;
		const char *t = luaL_tolstring(L, i, &len);
		if (i > 1)
			s += "\t";
		s += string(t, len);
		lua_pop(L, 1);
	}
	Runner *r = the(L);
	if (r->on_print)
		r->on_print(s);
	else
		fprintf(stderr, "%s\n", s.c_str());
	return 0;
}

// ---- the controls: properties and methods ----

static Runner::Obj *obj_at(lua_State *L, int i)
{
	return *(Runner::Obj **)luaL_checkudata(L, i, CTL_META);
}

// a method's first argument: the control itself if called with ":", else
// the first given (Button1.Clear() and Button1:Clear() both)
static int args_from(lua_State *L)
{
	return lua_touserdata(L, 1) && luaL_testudata(L, 1, CTL_META) ? 2 : 1;
}

static Runner::Obj *method_obj(lua_State *L) { return (Runner::Obj *)lua_touserdata(L, lua_upvalueindex(1)); }

static vector<string> *items_of(Runner::Obj *o)
{
	if (o->type == T_LISTBOX)
		return &((ItemList *)o->w)->items;
	if (o->type == T_COMBOBOX)
		return &((Popup *)o->w)->items;
	return 0;
}

static void items_changed(Runner::Obj *o)
{
	if (o->type == T_LISTBOX)
		((ItemList *)o->w)->changed();
	else {
		Popup *p = (Popup *)o->w;
		if (p->value >= (int)p->items.size())
			p->value = -1;
		p->redraw();
	}
}

static int m_additem(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	vector<string> *v = items_of(o);
	string s = luaL_tolstring(L, a, NULL);
	if (lua_isinteger(L, a + 1)) {
		int at = lua_tointeger(L, a + 1);
		if (at < 1 || at > (int)v->size() + 1)
			return luaL_error(L, "AddItem: no place %d in %s (1 to %d)", at, o->name.c_str(), (int)v->size() + 1);
		v->insert(v->begin() + at - 1, s);
	} else
		v->push_back(s);
	items_changed(o);
	return 0;
}

static int m_removeitem(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	vector<string> *v = items_of(o);
	int at = luaL_checkinteger(L, a);
	if (at < 1 || at > (int)v->size())
		return luaL_error(L, "RemoveItem: %s has no item %d", o->name.c_str(), at);
	v->erase(v->begin() + at - 1);
	if (o->type == T_LISTBOX) {
		ItemList *l = (ItemList *)o->w;
		l->sel.clear();
		l->cur = -1;
	}
	items_changed(o);
	return 0;
}

static int m_clear(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	if (o->type == T_CANVAS)
		((Canvas *)o->w)->cls();
	else if (o->type == T_TEXTBOX)
		((Field *)o->w)->set("");
	else if (o->type == T_TEXTAREA)
		((TextEdit *)o->w)->set("");
	else if (vector<string> *v = items_of(o)) {
		v->clear();
		if (o->type == T_LISTBOX) {
			ItemList *l = (ItemList *)o->w;
			l->sel.clear();
			l->cur = -1;
		}
		items_changed(o);
	}
	return 0;
}

static int num(lua_State *L, int i) { return (int)luaL_checknumber(L, i); }

static int m_line(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	((Canvas *)o->w)->line(num(L, a), num(L, a + 1), num(L, a + 2), num(L, a + 3));
	return 0;
}

static int m_box(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	((Canvas *)o->w)->box(num(L, a), num(L, a + 1), num(L, a + 2), num(L, a + 3));
	return 0;
}

static int pattern(lua_State *L, int i)
{
	string c = luaL_optstring(L, i, "black");
	if (c == "black") return NUG_BLACK;
	if (c == "gray" || c == "grey") return NUG_GRAY;
	if (c == "white") return NUG_WHITE;
	return luaL_error(L, "the color \"%s\" isn't black, gray or white", c.c_str());
}

static int m_fill(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	int x0 = num(L, a), y0 = num(L, a + 1), x1 = num(L, a + 2), y1 = num(L, a + 3);
	if (x1 < x0) std::swap(x0, x1);
	if (y1 < y0) std::swap(y0, y1);
	((Canvas *)o->w)->fill_box(x0, y0, x1 + 1, y1 + 1, pattern(L, a + 4));
	return 0;
}

static int m_point(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	int x = num(L, a), y = num(L, a + 1);
	((Canvas *)o->w)->fill_box(x, y, x + 1, y + 1, pattern(L, a + 2));
	return 0;
}

static int m_text(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	int x = num(L, a), y = num(L, a + 1);
	string s = luaL_tolstring(L, a + 2, NULL);
	((Canvas *)o->w)->print(x, y, s, lua_toboolean(L, a + 3));
	return 0;
}

static int m_setfocus(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	if (o->w && o->w->focusable())
		o->w->take_focus();
	return 0;
}

// ---- the Web control: Get, Post, Cancel; Done (text, status) or Error ----

// (a request's headers, as the program's table has them: { Accept = "..." })
static vector<string> headers_from(lua_State *L, int i)
{
	vector<string> h;
	if (!lua_istable(L, i))
		return h;
	lua_pushnil(L);
	while (lua_next(L, i)) {
		if (lua_type(L, -2) == LUA_TSTRING) {
			string v = luaL_tolstring(L, -1, NULL);
			lua_pop(L, 1);
			h.push_back(string(lua_tostring(L, -2)) + ": " + v);
		}
		lua_pop(L, 1);
	}
	return h;
}

static void web_go(lua_State *L, Runner::Obj *o, const string &method, const string &url, const string &body,
		   const vector<string> &h)
{
	Runner *r = o->run;
	if (o->req)		// (one at a time: the one before forgotten)
		web_forget(o->req);
	o->url = url;
	int g = r->gen;
	string n = o->name;
	o->req = web_request(method, url, body, h, [r, o, g, n](const WebAnswer &a) {
		if (r->gen != g || !r->L || r->stopping)
			return;
		o->req = 0;
		if (!a.err.empty()) {
			o->status = 0;
			o->text.clear();
			string m = a.err;
			if (!r->fire(n + "_Error", [r, m] { lua_pushstring(r->L, m.c_str()); return 1; }))
				r->fail(n + ": " + m + " (no " + n + "_Error to say so)");
			return;
		}
		o->status = a.status;
		o->text = a.text;
		o->url = a.url;
		r->fire(n + "_Done", [r, o] {
			lua_pushlstring(r->L, o->text.data(), o->text.size());
			lua_pushinteger(r->L, o->status);
			return 2;
		});
	});
	if (!o->req)
		luaL_error(L, "%s: couldn't start the request", o->name.c_str());
}

static int m_get(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	string url = luaL_checkstring(L, a);
	web_go(L, o, "GET", url, "", headers_from(L, a + 1));
	return 0;
}

static int m_post(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	int a = args_from(L);
	string url = luaL_checkstring(L, a);
	size_t n;
	const char *b = luaL_optlstring(L, a + 1, "", &n);
	vector<string> h = headers_from(L, a + 3);
	if (lua_isstring(L, a + 2))
		h.push_back(string("Content-Type: ") + lua_tostring(L, a + 2));
	web_go(L, o, "POST", url, string(b, n), h);
	return 0;
}

static int m_cancel(lua_State *L)
{
	Runner::Obj *o = method_obj(L);
	if (o->req) {
		web_forget(o->req);
		o->req = 0;
	}
	return 0;
}

static bool push_method(lua_State *L, Runner::Obj *o, const string &k)
{
	lua_CFunction f = 0;
	bool items = o->type == T_LISTBOX || o->type == T_COMBOBOX;
	if (items && k == "AddItem") f = m_additem;
	else if (items && k == "RemoveItem") f = m_removeitem;
	else if (k == "Clear" && (items || o->type == T_CANVAS || o->type == T_TEXTBOX || o->type == T_TEXTAREA)) f = m_clear;
	else if (o->type == T_CANVAS && k == "Cls") f = m_clear;
	else if (o->type == T_CANVAS && k == "Line") f = m_line;
	else if (o->type == T_CANVAS && k == "Box") f = m_box;
	else if (o->type == T_CANVAS && k == "Fill") f = m_fill;
	else if (o->type == T_CANVAS && k == "Point") f = m_point;
	else if (o->type == T_CANVAS && k == "Text") f = m_text;
	else if (k == "SetFocus" && o->w) f = m_setfocus;
	else if (o->type == T_WEB && k == "Get") f = m_get;
	else if (o->type == T_WEB && k == "Post") f = m_post;
	else if (o->type == T_WEB && k == "Cancel") f = m_cancel;
	if (!f)
		return false;
	lua_pushlightuserdata(L, o);
	lua_pushcclosure(L, f, 1);
	return true;
}

static void push_items(lua_State *L, const vector<string> &v)
{
	lua_createtable(L, v.size(), 0);
	for (size_t i = 0; i < v.size(); i++) {
		lua_pushstring(L, v[i].c_str());
		lua_rawseti(L, -2, i + 1);
	}
}

static int list_index(Runner::Obj *o)
{
	if (o->type == T_LISTBOX) {
		ItemList *l = (ItemList *)o->w;
		return l->cur >= 0 && l->picked(l->cur) ? l->cur + 1 : 0;
	}
	return ((Popup *)o->w)->value + 1;
}

static int l_index(lua_State *L)
{
	Runner::Obj *o = obj_at(L, 1);
	string k = luaL_checkstring(L, 2);
	Runner *r = o->run;
	Widget *w = o->w;
	if (k == "Name") { lua_pushstring(L, o->name.c_str()); return 1; }
	if (o->type == T_FORM) {
		Window *win = r->win;
		if (k == "Caption") { lua_pushstring(L, r->caption.c_str()); return 1; }
		if (k == "Width") { lua_pushinteger(L, win ? win->w : 0); return 1; }
		if (k == "Height") { lua_pushinteger(L, win ? win->h : 0); return 1; }
	}
	if (o->type == T_MENUITEM) {
		if (k == "Checked") { lua_pushboolean(L, o->checked); return 1; }
		if (k == "Enabled") { lua_pushboolean(L, o->enabled); return 1; }
	}
	if (o->type == T_TIMER) {
		if (k == "Interval") { lua_pushinteger(L, o->interval); return 1; }
		if (k == "Enabled") { lua_pushboolean(L, o->enabled); return 1; }
	}
	if (o->type == T_WEB) {
		if (k == "Busy") { lua_pushboolean(L, o->req != 0); return 1; }
		if (k == "Status") { lua_pushinteger(L, o->status); return 1; }
		if (k == "Text") { lua_pushlstring(L, o->text.data(), o->text.size()); return 1; }
		if (k == "URL") { lua_pushstring(L, o->url.c_str()); return 1; }
	}
	if (w) {
		if (k == "Left") { lua_pushinteger(L, w->r.x); return 1; }
		if (k == "Top") { lua_pushinteger(L, w->r.y); return 1; }
		if (k == "Width") { lua_pushinteger(L, w->r.w); return 1; }
		if (k == "Height") { lua_pushinteger(L, w->r.h); return 1; }
		if (k == "Enabled") { lua_pushboolean(L, w->enabled); return 1; }
		if (k == "Visible") { lua_pushboolean(L, w->shown); return 1; }
	}
	switch (o->type) {
	case T_LABEL:
		if (k == "Caption") { lua_pushstring(L, ((Label *)w)->t.c_str()); return 1; }
		if (k == "Bold") { lua_pushboolean(L, ((Label *)w)->bold); return 1; }
		if (k == "Align") { int a = ((Label *)w)->align; lua_pushstring(L, a < 0 ? "left" : a ? "right" : "center"); return 1; }
		break;
	case T_BUTTON:
		if (k == "Caption") { lua_pushstring(L, ((Button *)w)->t.c_str()); return 1; }
		break;
	case T_TEXTBOX:
		if (k == "Text") { lua_pushstring(L, ((Field *)w)->value().c_str()); return 1; }
		if (k == "Password") { lua_pushboolean(L, ((Field *)w)->secret); return 1; }
		break;
	case T_CHECKBOX:
		if (k == "Caption") { lua_pushstring(L, ((Check *)w)->t.c_str()); return 1; }
		if (k == "Value") { lua_pushboolean(L, ((Check *)w)->on); return 1; }
		break;
	case T_COMBOBOX: case T_LISTBOX: {
		vector<string> *v = items_of(o);
		if (k == "Items") { push_items(L, *v); return 1; }
		if (k == "ListIndex") { lua_pushinteger(L, list_index(o)); return 1; }
		if (k == "ListCount") { lua_pushinteger(L, v->size()); return 1; }
		if (k == "Text") { int i = list_index(o); lua_pushstring(L, i > 0 ? (*v)[i - 1].c_str() : ""); return 1; }
		break;
	}
	case T_TEXTAREA:
		if (k == "Text") { lua_pushstring(L, ((TextEdit *)w)->text.c_str()); return 1; }
		break;
	}
	if (push_method(L, o, k))
		return 1;
	return luaL_error(L, "%s has no property or method called %s", o->name.c_str(), k.c_str());
}

static vector<string> items_from(lua_State *L, int i)
{
	vector<string> v;
	if (lua_istable(L, i)) {
		int n = luaL_len(L, i);
		for (int k = 1; k <= n; k++) {
			lua_geti(L, i, k);
			v.push_back(luaL_tolstring(L, -1, NULL));
			lua_pop(L, 2);
		}
	} else
		v = split_items(luaL_checkstring(L, i));
	return v;
}

static int l_newindex(lua_State *L)
{
	Runner::Obj *o = obj_at(L, 1);
	string k = luaL_checkstring(L, 2);
	Runner *r = o->run;
	Widget *w = o->w;
	auto str = [&] { return string(luaL_tolstring(L, 3, NULL)); };
	if (o->type == T_FORM) {
		if (k == "Caption") { r->caption = str(); if (r->win) r->win->title(r->caption); return 0; }
		return luaL_error(L, "the form's %s can't be changed while it runs", k.c_str());
	}
	if (o->type == T_MENUITEM) {
		if (k == "Checked") { o->checked = lua_toboolean(L, 3); App::get().check(o->item_id, o->checked); return 0; }
		if (k == "Enabled") { o->enabled = lua_toboolean(L, 3); App::get().enable(o->item_id, o->enabled); return 0; }
		return luaL_error(L, "a menu item has no %s to set (Checked, Enabled)", k.c_str());
	}
	if (o->type == T_TIMER) {
		if (k == "Interval") { o->interval = (int)luaL_checknumber(L, 3); r->timer_arm(o); return 0; }
		if (k == "Enabled") { o->enabled = lua_toboolean(L, 3); r->timer_arm(o); return 0; }
		return luaL_error(L, "a timer has no %s to set", k.c_str());
	}
	if (o->type == T_WEB)
		return luaL_error(L, "%s's %s can't be set (Get or Post a web address)", o->name.c_str(), k.c_str());
	Rect g = w->r;
	if (k == "Left") { g.x = num(L, 3); move_widget(w, g); return 0; }
	if (k == "Top") { g.y = num(L, 3); move_widget(w, g); return 0; }
	if (k == "Width") { g.w = std::max(1, num(L, 3)); move_widget(w, g); return 0; }
	if (k == "Height") { g.h = std::max(1, num(L, 3)); move_widget(w, g); return 0; }
	if (k == "Enabled") { enable_widget(w, lua_toboolean(L, 3)); return 0; }
	if (k == "Visible") { show_widget(w, lua_toboolean(L, 3)); return 0; }
	switch (o->type) {
	case T_LABEL: {
		Label *l = (Label *)w;
		if (k == "Caption") { l->set(str()); return 0; }
		if (k == "Bold") { l->bold = lua_toboolean(L, 3); l->redraw(); return 0; }
		if (k == "Align") { string a = str(); l->align = a == "center" ? 0 : a == "right" ? 1 : -1; l->redraw(); return 0; }
		break;
	}
	case T_BUTTON:
		if (k == "Caption") { ((Button *)w)->t = str(); w->redraw(); return 0; }
		break;
	case T_TEXTBOX:
		if (k == "Text") { ((Field *)w)->set(str()); return 0; }
		if (k == "Password") { ((Field *)w)->secret = lua_toboolean(L, 3); w->redraw(); return 0; }
		break;
	case T_CHECKBOX:
		if (k == "Caption") { ((Check *)w)->t = str(); w->redraw(); return 0; }
		if (k == "Value") { ((Check *)w)->set(lua_toboolean(L, 3)); return 0; }
		break;
	case T_COMBOBOX: case T_LISTBOX:
		if (k == "Items") {
			vector<string> v = items_from(L, 3);
			if (o->type == T_LISTBOX)
				((ItemList *)w)->set_items(v);
			else
				((Popup *)w)->set_items(v, -1);
			return 0;
		}
		if (k == "ListIndex") {
			int i = num(L, 3);
			int n = items_of(o)->size();
			if (i < 0 || i > n)
				return luaL_error(L, "%s has no item %d (1 to %d, or 0 for none)", o->name.c_str(), i, n);
			if (o->type == T_LISTBOX) {
				ItemList *l = (ItemList *)w;
				if (i)
					l->select(i - 1);
				else {
					l->sel.clear();
					l->cur = -1;
					l->changed();
				}
			} else
				((Popup *)w)->set(i - 1);
			return 0;
		}
		break;
	case T_TEXTAREA:
		if (k == "Text") { ((TextEdit *)w)->set(str()); return 0; }
		break;
	}
	return luaL_error(L, "%s has no property called %s to set", o->name.c_str(), k.c_str());
}

static int l_tostring(lua_State *L)
{
	Runner::Obj *o = obj_at(L, 1);
	lua_pushfstring(L, "%s (%s)", o->name.c_str(), info(o->type).name);
	return 1;
}

// ---- the program ----

static void hook(lua_State *L, lua_Debug *)
{
	Runner *r = the(L);
	if (r->stopping)
		luaL_error(L, "%s", END_MARK);
	if (now_ms() - r->started > LONG_MS)
		luaL_error(L, "This has run for %d seconds without stopping (a loop that never ends?)", LONG_MS / 1000);
}

Runner::Runner() : win(0), menus_base(99), L(0), depth(0), started(0), stopping(false), failed(false), gen(0), torn(true) {}

Runner::~Runner()
{
	if (L) {
		stopping = true;
		depth = 0;
		on_error = nullptr;
		on_stopped = nullptr;
		teardown(gen);
	}
}

void Runner::fail(const string &msg)
{
	if (failed || stopping)
		return;
	failed = true;
	fail_msg = msg;
	stop();
}

bool Runner::fire(const string &fname, std::function<int()> args)
{
	if (!L || stopping)
		return false;
	lua_getglobal(L, fname.c_str());
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	int n = args ? args() : 0;
	if (depth++ == 0)
		started = now_ms();
	int rc = lua_pcall(L, n, 0, 0);
	depth--;
	if (rc != LUA_OK) {
		string m = lua_tostring(L, -1) ? lua_tostring(L, -1) : "an error";
		lua_pop(L, 1);
		if (m.find(END_MARK) == string::npos)
			fail(m);
	} else if (depth == 0)
		started = now_ms();
	return true;
}

void Runner::timer_arm(Obj *o)
{
	App &a = App::get();
	if (o->timer_id) {
		a.cancel(o->timer_id);
		o->timer_id = 0;
	}
	if (!o->enabled || o->interval <= 0 || stopping)
		return;
	int ms = o->interval < 20 ? 20 : o->interval;
	o->timer_id = a.after(ms, [this, o] {
		o->timer_id = 0;
		fire(o->name + "_Timer");
		timer_arm(o);
	});
}

bool Runner::start(const Project &p, int x, int y, string &err, int &line)
{
	err.clear();
	line = 0;
	L = luaL_newstate();
	*(Runner **)lua_getextraspace(L) = this;
	luaL_openlibs(L);
	lua_register(L, "print", l_print);
	lua_register(L, "MsgBox", l_msgbox);
	lua_register(L, "Ask", l_ask);
	lua_register(L, "InputBox", l_inputbox);
	lua_register(L, "Beep", l_beep);
	lua_register(L, "End", l_end);
	web_open_lib(L);		// (JsonDecode, JsonEncode, UrlEncode)
	luaL_newmetatable(L, CTL_META);
	lua_pushcfunction(L, l_index);
	lua_setfield(L, -2, "__index");
	lua_pushcfunction(L, l_newindex);
	lua_setfield(L, -2, "__newindex");
	lua_pushcfunction(L, l_tostring);
	lua_setfield(L, -2, "__tostring");
	lua_pop(L, 1);
	stopping = failed = false;
	fail_msg.clear();
	gen++;
	caption = p.form.get("Caption");
	depth = 0;
	torn = false;
	started = now_ms();
	lua_sethook(L, hook, LUA_MASKCOUNT, 200000);

	// the code first: it won't load, nothing's opened
	string code = p.code;
	if (luaL_loadbuffer(L, code.data(), code.size(), "=code") != LUA_OK) {
		string m = lua_tostring(L, -1);
		err = error_text(m);
		line = error_line(m);
		lua_close(L);
		L = 0;
		torn = true;
		return false;
	}
	// the form, its controls: each a Lua object by its name
	int W = std::max(60, p.form.geti("Width")), H = std::max(30, p.form.geti("Height"));
	win = new Window(W, H, p.form.get("Caption"), 0, x, y);
	auto make_obj = [&](int type, const string &name, Widget *w) {
		Obj *o = new Obj{ this, type, name, w, 0, false, 0, 0, false };
		objs.push_back(o);
		*(Obj **)lua_newuserdatauv(L, sizeof(Obj *), 0) = o;
		luaL_setmetatable(L, CTL_META);
		lua_setglobal(L, name.c_str());
		return o;
	};
	make_obj(T_FORM, p.form.name(), 0);
	// (its menus, after any there are: VisualLua's own, while it runs there)
	App &app = App::get();
	menus_base = app.menus();
	for (const Menu &m : p.menus) {
		int mid = app.menu(m.title);
		if (mid < 0)
			break;
		for (const MenuItem &it : m.items) {
			if (it.name.empty()) {
				app.item(mid, "-", 0, NULL);
				continue;
			}
			string n = it.name;
			int id = app.item(mid, it.caption.empty() ? n : it.caption, it.key, [this, n] { fire(n + "_Click"); });
			Obj *o = make_obj(T_MENUITEM, n, 0);
			o->item_id = id;
			o->enabled = true;
		}
	}
	if (p.form.name() != "Form")
		make_obj(T_FORM, "Form", 0);
	for (const Ctl &c : p.ctls) {
		Widget *w = make_widget(win, c, false);
		Obj *o = make_obj(c.type, c.name(), w);
		string n = c.name();
		switch (c.type) {
		case T_LABEL: ((ClickLabel *)w)->on_click = [this, n] { fire(n + "_Click"); }; break;
		case T_BUTTON: ((Button *)w)->on_click = [this, n] { fire(n + "_Click"); }; break;
		case T_TEXTBOX: {
			Field *f = (Field *)w;
			f->on_change = [this, n] { fire(n + "_Change"); };
			f->on_enter = [this, n, f] {
				if (!fire(n + "_Enter") && f->win->def)	// (no handler: the default button)
					f->win->def->push();
			};
			break;
		}
		case T_CHECKBOX: ((Check *)w)->on_change = [this, n] { fire(n + "_Click"); }; break;
		case T_COMBOBOX: ((Popup *)w)->on_change = [this, n] { fire(n + "_Change"); }; break;
		case T_LISTBOX: {
			ItemList *l = (ItemList *)w;
			l->on_select = [this, n] { fire(n + "_Click"); };
			l->on_open = [this, n](int) { fire(n + "_DblClick"); };
			break;
		}
		case T_TEXTAREA: ((TextEdit *)w)->on_change = [this, n] { fire(n + "_Change"); }; break;
		case T_CANVAS: {
			Canvas *cv = (Canvas *)w;
			auto xy = [this](int px, int py) {
				return [this, px, py] { lua_pushinteger(L, px); lua_pushinteger(L, py); return 2; };
			};
			cv->on_down = [this, n, xy](int px, int py) { fire(n + "_MouseDown", xy(px, py)); };
			cv->on_drag = [this, n, xy](int px, int py) { fire(n + "_MouseMove", xy(px, py)); };
			cv->on_up = [this, n, xy](int px, int py) { fire(n + "_MouseUp", xy(px, py)); };
			break;
		}
		case T_TIMER:
			o->interval = c.geti("Interval");
			o->enabled = c.getb("Enabled");
			break;
		}
	}
	string fname = p.form.name();
	win->on_key = [this, fname](const KeyEv &k) {
		string s;
		switch (k.key) {
		case K_CHAR: { char b[2] = { (char)k.c, 0 }; s = b; break; }
		case K_UP: s = "Up"; break;
		case K_DOWN: s = "Down"; break;
		case K_LEFT: s = "Left"; break;
		case K_RIGHT: s = "Right"; break;
		case K_RETURN: s = "Return"; break;
		case K_ESCAPE: s = "Escape"; break;
		case K_TAB: s = "Tab"; break;
		case K_BACKSPACE: s = "Backspace"; break;
		case K_DELETE: s = "Delete"; break;
		case K_HOME: s = "Home"; break;
		case K_END: s = "End"; break;
		case K_PGUP: s = "PageUp"; break;
		case K_PGDN: s = "PageDown"; break;
		default: return false;
		}
		return fire(fname + "_KeyPress", [this, s] { lua_pushstring(L, s.c_str()); return 1; });
	};
	win->on_close = [this, fname] {
		fire(fname + "_Unload");
		stop();
		return true;
	};
	win->focus_next(1);
	// the code's own lines (its functions made), then Form_Load
	depth++;
	int rc = lua_pcall(L, 0, 0, 0);
	depth--;
	if (rc != LUA_OK) {
		string m = lua_tostring(L, -1);
		lua_pop(L, 1);
		if (m.find(END_MARK) == string::npos)
			fail(m);
		return true;
	}
	fire(fname + "_Load");
	for (Obj *o : objs)
		if (o->type == T_TIMER)
			timer_arm(o);
	return true;
}

void Runner::stop()
{
	if (!L || torn)
		return;
	if (!stopping) {
		stopping = true;
		lua_sethook(L, hook, LUA_MASKCOUNT, 100);	// (a handler still running: ended soon)
	}
	int g = gen;
	App::get().after(0, [this, g] { teardown(g); });
}

void Runner::teardown(int g)
{
	if (torn || !L || g != gen)
		return;
	if (depth > 0) {			// (Lua still on the way out: a moment)
		App::get().after(20, [this, g] { teardown(g); });
		return;
	}
	torn = true;
	App &a = App::get();
	for (Obj *o : objs) {
		if (o->timer_id)
			a.cancel(o->timer_id);
		if (o->req)		// (a request still out: its answer dropped)
			web_forget(o->req);
	}
	if (win) {
		win->close();
		Window *w = win;
		win = 0;
		a.after(0, [w] { delete w; });
	}
	lua_close(L);
	L = 0;
	a.menus_keep(menus_base);	/* (its menus gone from the bar) */
	for (Obj *o : objs)
		delete o;
	objs.clear();
	if (failed) {
		if (on_error)
			on_error(error_text(fail_msg), error_line(fail_msg));
	} else if (on_stopped)
		on_stopped();
}

}  // namespace vl
