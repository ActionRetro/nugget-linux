// project.h: VisualLua's project -- a form, its controls, and the Lua code
// behind them; the kinds of control, their properties and events; the
// project's file (.vlu: plain text, a line a control, then the code)
#ifndef VLUA_PROJECT_H
#define VLUA_PROJECT_H
#include <string>
#include <vector>
#include <map>

namespace vl {

using std::string;
using std::vector;

enum Type { T_FORM, T_LABEL, T_BUTTON, T_TEXTBOX, T_CHECKBOX, T_COMBOBOX, T_LISTBOX, T_TEXTAREA,
	    T_TIMER, T_CANVAS, T_WEB, T_MENUITEM, T_COUNT };	// (T_MENUITEM: not in the Toolbox -- the Menu Editor's)

// (not seen as it runs: a Timer, a Web -- an icon in the designer, 24 square)
inline bool unseen(int type) { return type == T_TIMER || type == T_WEB; }

enum Kind { K_STR, K_INT, K_BOOL, K_ITEMS, K_ALIGN };	// (K_ITEMS: "a|b|c")

struct Prop {
	const char *name;
	Kind kind;
};

struct Event {
	const char *name;
	const char *args;	// (the handler's: "" or "x, y")
};

struct TypeInfo {
	const char *name;	// ("Button": the file's and the toolbox's)
	int w, h;		// (a new one's size)
	vector<Prop> props;	// (Name first)
	vector<Event> events;	// (the first: a double-click's in the designer)
	const char *about;	// (the status line's, in the toolbox)
};

const TypeInfo &info(int type);
int type_named(const string &name);	// (-1: none)
Kind prop_kind(int type, const string &prop);	// (K_STR for unknown)

struct Ctl {
	int type;
	std::map<string, string> p;	// (each property's value, as text)
	string name() const { return get("Name"); }
	string get(const string &k) const;
	int geti(const string &k) const;
	bool getb(const string &k) const;
	void set(const string &k, const string &v) { p[k] = v; }
	void seti(const string &k, int v) { p[k] = std::to_string(v); }
};

Ctl make_ctl(int type, const string &name);	// (its defaults)
vector<string> split_items(const string &s);	// ("a|b|c")
string join_items(const vector<string> &v);

// the program's menus, in the menu bar while it runs: a menu's items, each
// a name (its code's Name_Click) and words, its Command-key; or a line
struct MenuItem {
	string name, caption;	// (name "": a line between)
	char key;		// (a capital letter, 0 none)
	string was;		// (the Menu Editor's: its name as it opened -- not kept)
};
struct Menu {
	string title;
	vector<MenuItem> items;
};
#define MAX_MENUS 3		// (the desktop's menu bar: room for three beside VisualLua's)

struct Project {
	Ctl form;
	vector<Ctl> ctls;
	vector<Menu> menus;
	string code;
	Project();
	int find(const string &name) const;	// (-1 the form or none: see is_form)
	bool name_used(const string &name) const;	// (the form's, the controls', the menu items')
	string new_name(int type) const;	// (Button1, Button2...)
	string save() const;		// (the file's text)
	bool load(const string &text, string &err);
};

bool valid_name(const string &s);	// (a Lua name, not a keyword)

// the code: where a handler is ("function Button1_Click("), -1 if not there
int find_handler(const string &code, const string &fname);
string stub(const string &fname, const char *args);	// ("function f(args)\n\t\nend\n")
int line_start(const string &text, int line);	// (1-based line -> its byte)

}  // namespace vl

#endif
