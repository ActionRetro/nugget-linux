// VisualLua: programs made the way Visual Basic made them, on Nugget Linux
// for the 68030 Macs (the SE/30) -- controls drawn on a form from a
// toolbox, their properties set in a list, and Lua code behind them, a
// function for each thing that happens (Button1_Click). Run tries it at
// once; Make App makes it an app of its own.
//
// Three windows: the Toolbox (with the properties of what's picked), the
// form as it's being made, and the code. Running, the form being made is
// put away and the program's own takes its place.
//
// A made app is VisualLua itself with its project after it (the project's
// text, its length, "VLUAPROJ", then the app trailer): started, VisualLua
// finds it there and runs it, no designer.
#include "project.h"
#include "widgets.h"
#include "run.h"
#include "lua.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <signal.h>
#include <algorithm>
#include <sys/stat.h>
#include <ctype.h>

using namespace vl;

#define VERSION "1.0"

static const char *ABOUT =
	"VisualLua " VERSION "\n"
	"Programs made as Visual Basic made them:\n"
	"controls drawn on a form, and Lua code\n"
	"behind them. Run tries one at once; Make\n"
	"App makes it an app of its own.\n"
	"\n"
	"Lua 5.4 (lua.org, MIT license).";

static const char *HELP =
	"VisualLua\n"
	"Pick a control in the Toolbox, then drag on the form to draw it. Drag one to move it, its\n"
	"handles to size it. Set its properties in the list under the Toolbox: pick one, type its\n"
	"value in the field below, press Return. Double-click a control to write its code: a\n"
	"function for what happens to it, Button1_Click(). Run > Start (Command-R) runs it.\n"
	"In code, a control is its name: Label1.Caption = \"Hi\", TextBox1.Text, ListBox1.AddItem(\"x\").\n"
	"MsgBox(text), Ask(text) gives true or false, InputBox(prompt) the words typed. End() stops.\n"
	"A Timer calls its Timer1_Timer() every Interval milliseconds. A Canvas draws: Line, Box,\n"
	"Fill, Point, Text, Cls. A Web gets from the internet: Web1.Get(url), then Web1_Done(text,\n"
	"status) has the answer; JsonDecode(text) makes an API's JSON Lua tables. print() writes\n"
	"below the code. The keys: Delete deletes what's picked, the arrows (or W, A, S, D) move it.";

static App &app = App::get();
static Project prj;
static string prj_path;			// ("" not saved yet)
static bool dirty;
static Runner runner;

static Window *tools, *formw, *codew;
static int sel = -1;			// (the control picked: -1 the form)
static int tool;			// (the Toolbox's: 0 the pointer, else a type)
static vector<Widget *> dw;		// (each control's in the form being made)

static void props_fill();
static void design_open();
static void design_close();
static void code_open();
static void code_goto(const string &fname, const char *args, bool make);
static void code_goto_line(int line);
static void select_ctl(int i);
static void objects_fill();

static string projects_dir()
{
	struct stat st;
	string d = stat("/hd", &st) == 0 ? "/hd/VisualLua" : string(getenv("HOME") ? getenv("HOME") : "/root") + "/VisualLua";
	mkdir(d.c_str(), 0755);
	return d;
}

static string prj_name()
{
	if (prj_path.empty())
		return "Untitled";
	string n = prj_path.substr(prj_path.rfind('/') + 1);
	if (n.size() > 4 && n.compare(n.size() - 4, 4, ".vlu") == 0)
		n.erase(n.size() - 4);
	return n;
}

static void title_tools()
{
	if (tools)
		tools->title(runner.running() ? "Running" : "Toolbox");
	if (codew)
		codew->title("Code: " + prj_name());
}

static void changed()
{
	dirty = true;
}

static Ctl &cur_ctl() { return sel >= 0 && sel < (int)prj.ctls.size() ? prj.ctls[sel] : prj.form; }

static Rect ctl_rect(const Ctl &c)
{
	if (unseen(c.type))
		return Rect(c.geti("Left"), c.geti("Top"), 24, 24);
	return Rect(c.geti("Left"), c.geti("Top"), c.geti("Width"), c.geti("Height"));
}

// ---- the Toolbox ----

// 16 x 16 pictures, a row a string ('#' black)
static vector<unsigned short> icon(const char *rows[16])
{
	vector<unsigned short> v(16);
	for (int y = 0; y < 16; y++)
		for (int x = 0; x < 16; x++)
			if (rows[y][x] == '#')
				v[y] |= 0x8000 >> x;
	return v;
}

static const char *IC_POINTER[16] = {
	"................", "....#...........", "....##..........", "....###.........",
	"....####........", "....#####.......", "....######......", "....#######.....",
	"....########....", "....#####.......", "....##.##.......", "....#...##......",
	"........##......", ".........##.....", ".........##.....", "................" };
static const char *IC_LABEL[16] = {
	"................", "................", ".......##.......", "......####......",
	"......#..#......", ".....##..##.....", ".....#....#.....", "....##....##....",
	"....########....", "...##......##...", "...#........#...", "..###......###..",
	"................", "................", "................", "................" };
static const char *IC_BUTTON[16] = {
	"................", "................", "................", "...##########...",
	"..#..........#..", ".#............#.", ".#..########..#.", ".#............#.",
	".#..######....#.", ".#............#.", "..#..........#..", "...##########...",
	"................", "................", "................", "................" };
static const char *IC_TEXTBOX[16] = {
	"................", "................", "................", "################",
	"#..............#", "#.##.#...#.....#", "#.#..#...#.....#", "#..#.##..#.....#",
	"#.##.#.#.#.....#", "#....##...#....#", "#..............#", "################",
	"................", "................", "................", "................" };
static const char *IC_CHECK[16] = {
	"................", "................", "................", "#########.......",
	"##.....##.......", "#.#...#.#.......", "#..#.#..#..####.", "#...#...#.......",
	"#..#.#..#..###..", "#.#...#.#.......", "##.....##.......", "#########.......",
	"................", "................", "................", "................" };
static const char *IC_COMBO[16] = {
	"................", "................", "................", "###############.",
	"#.............##", "#.######......##", "#..........#..##", "#.#####...###.##",
	"#.........#####.", "#.............##", "###############.", ".###############",
	"................", "................", "................", "................" };
static const char *IC_LIST[16] = {
	"################", "#...........#..#", "#.#######...#..#", "#...........####",
	"#############..#", "#############..#", "#...........#..#", "#.######....#..#",
	"#...........#..#", "#.########..#..#", "#...........#..#", "#.#####.....####",
	"#...........#..#", "#.#######...#..#", "#...........#..#", "################" };
static const char *IC_AREA[16] = {
	"################", "#...........#..#", "#.#########.#..#", "#...........####",
	"#.########..#..#", "#...........#..#", "#.#####.....#..#", "#...........#..#",
	"#.#########.#..#", "#...........#..#", "#.######....#..#", "#...........####",
	"#.#########.#..#", "#...........#..#", "#.#######...#..#", "################" };
static const char *IC_TIMER[16] = {
	"......####......", ".......##.......", ".....######.....", "...##......##...",
	"..#....##....#..", "..#....##....#..", ".#.....##.....#.", ".#.....##.....#.",
	".#.....######.#.", ".#............#.", ".#............#.", "..#..........#..",
	"..#..........#..", "...##......##...", ".....######.....", "................" };
static const char *IC_WEB[16] = {
	".....######.....", "...##..##..##...", "..#...#..#...#..", ".#...#....#...#.",
	".#...#....#...#.", "################", "#....#....#....#", "#....#....#....#",
	"#....#....#....#", "#....#....#....#", "################", ".#...#....#...#.",
	".#...#....#...#.", "..#...#..#...#..", "...##..##..##...", ".....######....." };
static const char *IC_CANVAS[16] = {
	"################", "#..............#", "#..............#", "#.........###..#",
	"#........#...#.#", "#........#...#.#", "#.........###..#", "#..............#",
	"#.....#........#", "#....#.#.......#", "#...#...#......#", "#..#.....#..#..#",
	"#.#.......#.#..#", "##.........#...#", "#..............#", "################" };

class ToolButton : public Widget {
public:
	ToolButton(Window *w, int x, int y, int t, const char *pic[16])
		: Widget(w, x, y, 28, 24), type(t), bits_(icon(pic)) {}
	int type;
	vector<unsigned short> bits_;
	std::function<void()> on_click;
	void draw(const Rect &) override
	{
		bool on = tool == type;
		fill(r.x, r.y, r.x1(), r.y1(), on ? NUG_BLACK : NUG_WHITE);
		frame(r.x, r.y, r.x1(), r.y1());
		bits(r.x + 6, r.y + 4, 16, 16, bits_.data(), on ? NUG_CLEAR : NUG_OR);
	}
	bool down(int, int, int) override { if (on_click) on_click(); return false; }
};

static vector<ToolButton *> tbuttons;
static Label *tool_about;
static Popup *objs_pop;
static List *plist;
static Field *pfield;
static vector<string> prow;		// (the property shown in each row)

static void tool_set(int t)
{
	tool = t;
	for (ToolButton *b : tbuttons)
		b->redraw();
	tool_about->set(t ? string(info(t).name) + ": " + info(t).about : "Pick, move, size");
}

// ---- the form being made ----

class DesignLayer : public Widget {
public:
	DesignLayer(Window *w) : Widget(w, 0, 0, w->w, w->h), mode(0), band_on(false) { anchor = A_ALL; }
	int mode;			// (0 none, 1 moving, 2 sizing, 3 drawing a new one)
	int hx, hy;			// (sizing: which edges, -1 left/top, 1 right/bottom)
	int sx, sy;			// (where it was pressed)
	Rect orig, band;
	bool band_on;
	bool focusable() const override { return true; }
	void draw(const Rect &part) override;
	bool down(int x, int y, int clicks) override;
	void drag(int x, int y) override;
	void up(int x, int y) override;
	bool key(const KeyEv &k) override;
	bool edit(int id) override;
	bool can_edit(int id) const override;
	Rect handles_rect() const;
	void handles_dirty() { if (win) win->dirty(handles_rect()); }
};

static DesignLayer *layer;
static Ctl clip_ctl;
static bool clip_full;

static int snap(int v) { return (v + 2) & ~3; }

Rect DesignLayer::handles_rect() const
{
	if (sel < 0)
		return Rect();
	Rect c = ctl_rect(prj.ctls[sel]);
	return Rect(c.x - 7, c.y - 7, c.w + 14, c.h + 14);	// (a default button's ring as well)
}

static void handle_pts(const Rect &c, int *px, int *py)
{
	int xs[3] = { c.x - 2, c.x + c.w / 2 - 2, c.x1() - 3 }, ys[3] = { c.y - 2, c.y + c.h / 2 - 2, c.y1() - 3 };
	for (int i = 0, k = 0; i < 3; i++)
		for (int j = 0; j < 3; j++, k++) {
			px[k] = xs[j];
			py[k] = ys[i];
		}
}

void DesignLayer::draw(const Rect &)
{
	if (sel >= 0 && sel < (int)prj.ctls.size()) {
		Rect c = ctl_rect(prj.ctls[sel]);
		int px[9], py[9];
		handle_pts(c, px, py);
		bool timer = unseen(prj.ctls[sel].type);
		for (int k = 0; k < 9; k++)
			if (k != 4 && (!timer || k == 0 || k == 2 || k == 6 || k == 8))
				fill(px[k], py[k], px[k] + 5, py[k] + 5, NUG_BLACK);
	}
	if (band_on)
		frame(band.x, band.y, band.x1(), band.y1());
}

static int ctl_at(int x, int y)
{
	for (int i = prj.ctls.size(); i-- > 0;) {
		Rect c = ctl_rect(prj.ctls[i]);
		if (c.in(x, y))
			return i;
	}
	return -1;
}

static void ctl_moved(int i)
{
	Ctl &c = prj.ctls[i];
	apply(dw[i], c, true);
	layer->handles_dirty();
	changed();
}

bool DesignLayer::down(int x, int y, int clicks)
{
	take_focus();
	sx = x;
	sy = y;
	if (tool) {				// (a new one: drawn by dragging)
		mode = 3;
		band = Rect(snap(x), snap(y), 0, 0);
		band_on = true;
		return true;
	}
	// (a handle of the one picked: sized)
	if (sel >= 0) {
		Rect c = ctl_rect(prj.ctls[sel]);
		int px[9], py[9];
		handle_pts(c, px, py);
		bool timer = unseen(prj.ctls[sel].type);
		for (int k = 0; k < 9 && !timer; k++)
			if (k != 4 && x >= px[k] - 1 && x < px[k] + 6 && y >= py[k] - 1 && y < py[k] + 6) {
				mode = 2;
				hx = k % 3 - 1;
				hy = k / 3 - 1;
				orig = c;
				return true;
			}
	}
	int i = ctl_at(x, y);
	if (i != sel)
		select_ctl(i);
	if (clicks >= 2) {			// (its code: its first event's)
		const TypeInfo &t = info(cur_ctl().type);
		code_goto(cur_ctl().name() + "_" + t.events[0].name, t.events[0].args, true);
		mode = 0;
		return true;
	}
	if (i >= 0) {
		mode = 1;
		orig = ctl_rect(prj.ctls[i]);
	} else
		mode = 0;
	return true;
}

void DesignLayer::drag(int x, int y)
{
	int dx = x - sx, dy = y - sy;
	if (mode == 1 && sel >= 0) {
		Ctl &c = prj.ctls[sel];
		int nx = std::max(0, snap(orig.x + dx)), ny = std::max(0, snap(orig.y + dy));
		if (nx != c.geti("Left") || ny != c.geti("Top")) {
			layer->handles_dirty();
			c.seti("Left", nx);
			c.seti("Top", ny);
			ctl_moved(sel);
		}
	} else if (mode == 2 && sel >= 0) {
		Ctl &c = prj.ctls[sel];
		int x0 = orig.x, y0 = orig.y, x1 = orig.x1(), y1 = orig.y1();
		if (hx < 0) x0 = std::min(snap(orig.x + dx), x1 - 8);
		if (hx > 0) x1 = std::max(snap(orig.x1() + dx), x0 + 8);
		if (hy < 0) y0 = std::min(snap(orig.y + dy), y1 - 8);
		if (hy > 0) y1 = std::max(snap(orig.y1() + dy), y0 + 8);
		x0 = std::max(0, x0);
		y0 = std::max(0, y0);
		if (x0 != c.geti("Left") || y0 != c.geti("Top") || x1 - x0 != c.geti("Width") || y1 - y0 != c.geti("Height")) {
			layer->handles_dirty();
			c.seti("Left", x0);
			c.seti("Top", y0);
			c.seti("Width", x1 - x0);
			c.seti("Height", y1 - y0);
			ctl_moved(sel);
		}
	} else if (mode == 3) {
		win->dirty(Rect(band.x - 1, band.y - 1, band.w + 2, band.h + 2));
		int x0 = snap(sx), y0 = snap(sy), x1 = snap(x), y1 = snap(y);
		band = Rect(std::min(x0, x1), std::min(y0, y1), abs(x1 - x0), abs(y1 - y0));
		win->dirty(Rect(band.x - 1, band.y - 1, band.w + 2, band.h + 2));
	}
}

static void ctl_add(const Ctl &c);

void DesignLayer::up(int, int)
{
	if (mode == 3) {
		win->dirty(Rect(band.x - 1, band.y - 1, band.w + 2, band.h + 2));
		band_on = false;
		Ctl c = make_ctl(tool, prj.new_name(tool));
		c.seti("Left", band.x);
		c.seti("Top", band.y);
		if (band.w >= 8 && band.h >= 8 && !unseen(tool)) {	// (else: a click, its own size)
			c.seti("Width", band.w);
			c.seti("Height", band.h);
		}
		ctl_add(c);
		tool_set(0);
	} else if (mode)
		props_fill();
	mode = 0;
}

static void ctl_delete(int i)
{
	if (i < 0 || i >= (int)prj.ctls.size())
		return;
	layer->handles_dirty();
	Rect c = ctl_rect(prj.ctls[i]);
	formw->dirty(Rect(c.x - 5, c.y - 5, c.w + 10, c.h + 10));
	delete dw[i];
	dw.erase(dw.begin() + i);
	prj.ctls.erase(prj.ctls.begin() + i);
	sel = -1;
	changed();
	objects_fill();
	props_fill();
}

bool DesignLayer::key(const KeyEv &k)
{
	int c = k.key == K_CHAR ? tolower(k.c) : 0;
	if (k.key == K_DELETE || k.key == K_BACKSPACE) {
		ctl_delete(sel);
		return true;
	}
	if (k.key == K_TAB) {
		if (!prj.ctls.empty())
			select_ctl(sel + 1 >= (int)prj.ctls.size() ? -1 : sel + 1);
		return true;
	}
	int dx = k.key == K_LEFT || c == 'a' ? -1 : k.key == K_RIGHT || c == 'd' ? 1 : 0;
	int dy = k.key == K_UP || c == 'w' ? -1 : k.key == K_DOWN || c == 's' ? 1 : 0;
	if ((dx || dy) && sel >= 0) {
		Ctl &ct = prj.ctls[sel];
		layer->handles_dirty();
		ct.seti("Left", std::max(0, ct.geti("Left") + dx));
		ct.seti("Top", std::max(0, ct.geti("Top") + dy));
		ctl_moved(sel);
		props_fill();
		return true;
	}
	return dx || dy;
}

bool DesignLayer::can_edit(int id) const
{
	if (id == NUG_MPASTE)
		return clip_full;
	return sel >= 0 && (id == NUG_MCUT || id == NUG_MCOPY || id == NUG_MCLEAR);
}

bool DesignLayer::edit(int id)
{
	if ((id == NUG_MCUT || id == NUG_MCOPY) && sel >= 0) {
		clip_ctl = prj.ctls[sel];
		clip_full = true;
	}
	if ((id == NUG_MCUT || id == NUG_MCLEAR) && sel >= 0)
		ctl_delete(sel);
	if (id == NUG_MPASTE && clip_full) {
		Ctl c = clip_ctl;
		c.set("Name", prj.new_name(c.type));
		c.seti("Left", c.geti("Left") + 8);
		c.seti("Top", c.geti("Top") + 8);
		clip_ctl = c;
		ctl_add(c);
	}
	return true;
}

static void raise_layer()
{
	vector<Widget *> &v = formw->widgets;
	v.erase(std::find(v.begin(), v.end(), (Widget *)layer));
	v.push_back(layer);
}

static void ctl_add(const Ctl &c)
{
	prj.ctls.push_back(c);
	if (formw) {
		dw.push_back(make_widget(formw, c, true));
		raise_layer();
	}
	changed();
	objects_fill();
	select_ctl(prj.ctls.size() - 1);
}

static int design_x = 8, design_y = 44;

static void design_open()
{
	if (formw)
		return;
	int W = std::max(60, prj.form.geti("Width")), H = std::max(30, prj.form.geti("Height"));
	formw = new Window(W, H, prj.form.get("Caption"), NUG_GROW, design_x, design_y);
	nug_min_size(formw->id, 60, 30);
	dw.clear();
	for (const Ctl &c : prj.ctls)
		dw.push_back(make_widget(formw, c, true));
	layer = new DesignLayer(formw);
	formw->set_focus(layer);
	formw->on_size = [](int w, int h) {
		prj.form.seti("Width", w);
		prj.form.seti("Height", h);
		changed();
		if (sel < 0)
			props_fill();
	};
	formw->on_close = [] {
		Window *w = formw;
		formw = 0;
		layer = 0;
		dw.clear();
		app.after(0, [w] { delete w; });
		return true;
	};
}

static void design_close()
{
	if (formw && formw->on_close()) {}
}

// ---- picking, the properties ----

static void objects_fill()
{
	vector<string> v = { prj.form.name() };
	for (const Ctl &c : prj.ctls)
		v.push_back(c.name());
	objs_pop->set_items(v, sel + 1);
}

static void select_ctl(int i)
{
	if (i >= (int)prj.ctls.size())
		i = -1;
	if (layer)
		layer->handles_dirty();
	sel = i;
	if (layer)
		layer->handles_dirty();
	objs_pop->set(sel + 1);
	props_fill();
}

static void props_fill()
{
	const Ctl &c = cur_ctl();
	prow.clear();
	for (const Prop &p : info(c.type).props)
		prow.push_back(p.name);
	int keep = plist->cur;
	plist->changed();
	for (int r = 0; r < (int)prow.size(); r++)
		plist->changed_row(r);
	if (keep >= 0 && keep < (int)prow.size()) {
		plist->select(keep);
		pfield->set(c.get(prow[keep]));
	} else
		pfield->set("");
}

// a control renamed: its handlers in the code too
static void rename_code(int type, const string &from, const string &to)
{
	string &code = prj.code;
	for (const Event &e : info(type).events) {
		string a = "function " + from + "_" + e.name + "(", b = "function " + to + "_" + e.name + "(";
		size_t i = 0;
		while ((i = code.find(a, i)) != string::npos) {
			code.replace(i, a.size(), b);
			i += b.size();
		}
	}
}

static TextEdit *code_ed;

static bool prop_set(const string &k, string v)
{
	Ctl &c = cur_ctl();
	Kind kind = prop_kind(c.type, k);
	if (k == "Name") {
		if (v == c.name())
			return true;
		if (!valid_name(v)) {
			say("\"" + v + "\" can't be a name: use letters, digits and _, starting with a letter.");
			return false;
		}
		if (prj.name_used(v)) {
			say("Something is already called " + v + ".");
			return false;
		}
		if (code_ed)
			prj.code = code_ed->text;
		rename_code(c.type, c.name(), v);
		if (code_ed)
			code_ed->set(prj.code);
	} else if (kind == K_INT) {
		char *e;
		long n = strtol(v.c_str(), &e, 10);
		if (v.empty() || *e) {
			say(k + " is a number.");
			return false;
		}
		if ((k == "Width" || k == "Height") && n < 8)
			n = 8;
		v = std::to_string(n);
	} else if (kind == K_BOOL) {
		string l = v;
		for (char &ch : l)
			ch = tolower(ch);
		if (l == "true" || l == "yes" || l == "1")
			v = "true";
		else if (l == "false" || l == "no" || l == "0")
			v = "false";
		else {
			say(k + " is true or false.");
			return false;
		}
	} else if (kind == K_ALIGN) {
		if (v != "left" && v != "center" && v != "right") {
			say("Align is left, center or right.");
			return false;
		}
	}
	if (sel >= 0 && k == "Default" && v == "true")	// (one default button)
		for (size_t i = 0; i < prj.ctls.size(); i++)
			if ((int)i != sel && prj.ctls[i].type == T_BUTTON && prj.ctls[i].getb("Default")) {
				prj.ctls[i].set("Default", "false");
				if (formw)
					apply(dw[i], prj.ctls[i], true);
			}
	if (layer)
		layer->handles_dirty();
	c.set(k, v);
	changed();
	if (sel >= 0) {
		if (formw)
			apply(dw[sel], c, true);
	} else if (k == "Caption" && formw)
		formw->title(v);
	else if ((k == "Width" || k == "Height") && formw) {	// (made again at its new size)
		design_close();
		design_open();
	}
	if (layer)
		layer->handles_dirty();
	if (k == "Name")
		objects_fill();
	props_fill();
	return true;
}

// ---- the code ----

static Popup *code_obj, *code_ev;
static List *outl;
static vector<string> outs;

// the code's objects: the form, the controls, the menu items -- each's
// name and kind (the code window's pop-ups)
static vector<std::pair<string, int>> code_objects()
{
	vector<std::pair<string, int>> v = { { prj.form.name(), T_FORM } };
	for (const Ctl &c : prj.ctls)
		v.push_back({ c.name(), c.type });
	for (const Menu &m : prj.menus)
		for (const MenuItem &it : m.items)
			if (!it.name.empty())
				v.push_back({ it.name, T_MENUITEM });
	return v;
}

static void code_events_fill()
{
	vector<std::pair<string, int>> objs = code_objects();
	int o = code_obj->value;
	int type = o >= 0 && o < (int)objs.size() ? objs[o].second : T_FORM;
	vector<string> v;
	for (const Event &e : info(type).events)
		v.push_back(e.name);
	code_ev->set_items(v, -1);
}

static void code_objs_fill()
{
	vector<string> v;
	for (auto &o : code_objects())
		v.push_back(o.first);
	code_obj->set_items(v, sel + 1);
	code_events_fill();
}

static void out_add(const string &s)
{
	outs.push_back(s);
	if (outs.size() > 300)
		outs.erase(outs.begin(), outs.begin() + 100);
	if (outl) {
		outl->changed();
		outl->make_visible(outs.size() - 1);
	}
}

static void code_open()
{
	if (codew)
		return;
	int W = 330, H = 290;
	codew = new Window(W, H, "Code: " + prj_name(), NUG_GROW, 4, 40);
	nug_min_size(codew->id, 240, 140);
	code_obj = new Popup(codew, 4, 4, 160, 20);
	code_ev = new Popup(codew, 170, 4, W - 174, 20);
	code_obj->every = code_ev->every = true;	// (chosen again: gone to again)
	code_ev->anchor = A_LEFT | A_RIGHT | A_TOP;
	code_ed = new TextEdit(codew, 0, 28, W, H - 28 - 46);
	code_ed->anchor = A_ALL;
	outl = new List(codew, 0, H - 46, W, 46);
	outl->anchor = A_LEFT | A_RIGHT | A_BOTTOM;
	outl->count = [] { return (int)outs.size(); };
	outl->cell = [](int r, int) { return outs[r]; };
	code_ed->set(prj.code);
	code_ed->on_change = [] {
		prj.code = code_ed->text;
		changed();
	};
	// (a control picked: its first function there is, else its first event's
	// written -- as Visual Basic's)
	code_obj->on_change = [] {
		code_events_fill();
		vector<std::pair<string, int>> objs = code_objects();
		int o = code_obj->value;
		if (o < 0 || o >= (int)objs.size())
			return;
		const TypeInfo &ti = info(objs[o].second);
		for (const Event &e : ti.events)
			if (find_handler(code_ed->text, objs[o].first + "_" + e.name) >= 0) {
				code_goto(objs[o].first + "_" + e.name, e.args, false);
				return;
			}
		if (!ti.events.empty())
			code_goto(objs[o].first + "_" + ti.events[0].name, ti.events[0].args, true);
	};
	code_ev->on_change = [] {
		vector<std::pair<string, int>> objs = code_objects();
		int o = code_obj->value, e = code_ev->value;
		if (o < 0 || o >= (int)objs.size())
			return;
		const TypeInfo &t = info(objs[o].second);
		if (e >= 0 && e < (int)t.events.size())
			code_goto(objs[o].first + "_" + t.events[e].name, t.events[e].args, true);
	};
	code_objs_fill();
	outl->changed();
	if (!outs.empty())
		outl->make_visible(outs.size() - 1);
	codew->set_focus(code_ed);
	codew->on_close = [] {
		prj.code = code_ed->text;
		Window *w = codew;
		codew = 0;
		code_ed = 0;
		outl = 0;
		app.after(0, [w] { delete w; });
		return true;
	};
}

// the handler fname shown, its body picked (made first if make and it's not there)
static void code_goto(const string &fname, const char *args, bool make)
{
	code_open();
	string &t = code_ed->text;
	int at = find_handler(t, fname);
	if (at < 0) {
		if (!make)
			return;
		string add = stub(fname, args);
		int end = t.size();
		if (!t.empty())
			add = (t[t.size() - 1] == '\n' ? "\n" : "\n\n") + add;
		code_ed->replace_range(end, end, add);
		at = find_handler(code_ed->text, fname);
	}
	// (its first line at the top, the caret at its body's first line's end)
	size_t nl = code_ed->text.find('\n', at);
	size_t body_end = nl == string::npos ? code_ed->text.size() : code_ed->text.find('\n', nl + 1);
	if (body_end == string::npos)
		body_end = code_ed->text.size();
	code_ed->show_top(at);
	code_ed->select(body_end, body_end);
	codew->set_focus(code_ed);
	// (the pop-ups saying where: its control, its event)
	vector<std::pair<string, int>> objs = code_objects();
	for (int i = 0; i < (int)objs.size(); i++) {
		const TypeInfo &ti = info(objs[i].second);
		for (int e = 0; e < (int)ti.events.size(); e++)
			if (objs[i].first + "_" + ti.events[e].name == fname) {
				code_obj->set(i);
				code_events_fill();
				code_ev->set(e);
				return;
			}
	}
}

static void code_goto_line(int line)
{
	code_open();
	int a = line_start(code_ed->text, line);
	size_t e = code_ed->text.find('\n', a);
	code_ed->select(a, e == string::npos ? code_ed->text.size() : e);
	codew->set_focus(code_ed);
}

// ---- the Menu Editor: the program's menus ----

static string mnu_from(const string &caption)	// ("New Game" -> "mnuNewGame")
{
	string n = "mnu";
	bool up = true;
	for (char c : caption) {
		if (isalnum((unsigned char)c)) {
			n += up ? toupper((unsigned char)c) : c;
			up = false;
		} else
			up = true;
	}
	return n;
}

static string unique_name(const string &base, const vector<Menu> &ms, const MenuItem *self)
{
	auto used = [&](const string &n) {
		if (n == prj.form.name() || n == "Form" || prj.find(n) >= 0)
			return true;
		for (const Menu &m : ms)
			for (const MenuItem &it : m.items)
				if (&it != self && it.name == n)
					return true;
		return false;
	};
	if (!used(base))
		return base;
	for (int k = 2;; k++)
		if (!used(base + std::to_string(k)))
			return base + std::to_string(k);
}

static void menu_editor()
{
	if (runner.running())
		return;
	vector<Menu> ms = prj.menus;
	for (Menu &m : ms)
		for (MenuItem &it : m.items)
			it.was = it.name;
	struct Row { int m, i; };	// (i -1: the menu's title)
	vector<Row> rows;
	auto rows_make = [&] {
		rows.clear();
		for (int m = 0; m < (int)ms.size(); m++) {
			rows.push_back({ m, -1 });
			for (int i = 0; i < (int)ms[m].items.size(); i++)
				rows.push_back({ m, i });
		}
	};
	rows_make();
	int W = 420, H = 250;
	Window *w = new Window(W, H, "Menus");
	w->modal = true;
	List *l = new List(w, 10, 10, 200, H - 54);
	l->count = [&] { return (int)rows.size(); };
	l->cell = [&](int r, int) {
		const Row &rw = rows[r];
		if (rw.i < 0)
			return ms[rw.m].title;
		const MenuItem &it = ms[rw.m].items[rw.i];
		if (it.name.empty())
			return string("      ----------");
		return "      " + it.caption + (it.key ? string("   Cmd-") + it.key : string());
	};
	l->bold = [&](int r) { return rows[r].i < 0; };
	int x = 222, fw = W - x - 12;
	new Label(w, x, 8, fw, 16, "Caption:");
	Field *fcap = new Field(w, x, 24, fw, 20, 40);
	new Label(w, x, 48, fw, 16, "Name:");
	Field *fname = new Field(w, x, 64, fw, 20, 40);
	new Label(w, x, 88, 100, 20, "Command-key:");
	Field *fkey = new Field(w, x + 100, 88, 30, 20, 1);
	int bw = (fw - 6) / 2;
	Button *b_menu = new Button(w, x, 118, bw, 20, "New Menu");
	Button *b_item = new Button(w, x + bw + 6, 118, bw, 20, "New Item");
	Button *b_line = new Button(w, x, 144, bw, 20, "New Line");
	Button *b_del = new Button(w, x + bw + 6, 144, bw, 20, "Delete");
	Button *b_up = new Button(w, x, 170, bw, 20, "Move Up");
	Button *b_down = new Button(w, x + bw + 6, 170, bw, 20, "Move Down");
	Button *b_code = new Button(w, 10, H - 34, 100, 20, "Write Code");
	Button *done = new Button(w, W - 14 - 74, H - 34, 74, 20, "Done", true);

	auto cur = [&]() -> Row { int r = l->cur; return r >= 0 && r < (int)rows.size() ? rows[r] : Row{ -1, -1 }; };
	auto item = [&]() -> MenuItem * { Row r = cur(); return r.m >= 0 && r.i >= 0 ? &ms[r.m].items[r.i] : nullptr; };
	auto show = [&] {
		Row r = cur();
		MenuItem *it = item();
		bool on = r.m >= 0, isitem = it && !it->name.empty();
		fcap->enable(on && (r.i < 0 || isitem));
		fname->enable(isitem);
		fkey->enable(isitem);
		fcap->set(!on ? "" : r.i < 0 ? ms[r.m].title : isitem ? it->caption : "");
		fname->set(isitem ? it->name : "");
		fkey->set(isitem && it->key ? string(1, it->key) : "");
		b_item->enable(on || !ms.empty());
		b_line->enable(on);
		b_del->enable(on);
		b_up->enable(on);
		b_down->enable(on);
		b_code->enable(isitem);
		b_menu->enable(ms.size() < MAX_MENUS);
	};
	auto pick = [&](int m, int i) {
		rows_make();
		for (int k = 0; k < (int)rows.size(); k++)
			if (rows[k].m == m && rows[k].i == i)
				l->select(k);
		l->changed();
		show();
	};
	l->on_select = show;
	fcap->on_change = [&] {
		Row r = cur();
		if (r.m < 0)
			return;
		if (r.i < 0)
			ms[r.m].title = fcap->value();
		else if (MenuItem *it = item()) {
			// (its name following the words, till it's given one of its own)
			bool auto_name = it->name == unique_name(mnu_from(it->caption), ms, it) ||
					 it->name.compare(0, 7, "mnuItem") == 0;
			it->caption = fcap->value();
			if (auto_name && !it->caption.empty()) {
				it->name = unique_name(mnu_from(it->caption), ms, it);
				fname->set(it->name);
			}
		}
		l->changed_row(l->cur);
	};
	fname->on_change = [&] { if (MenuItem *it = item()) it->name = fname->value(); };
	fkey->on_change = [&] {
		if (MenuItem *it = item()) {
			string k = fkey->value();
			it->key = k.empty() || !isalpha((unsigned char)k[0]) ? 0 : toupper((unsigned char)k[0]);
			l->changed_row(l->cur);
		}
	};
	b_menu->on_click = [&] {
		if (ms.size() >= MAX_MENUS)
			return;
		Menu m;
		m.title = ms.empty() ? "Game" : "Menu" + std::to_string(ms.size() + 1);
		ms.push_back(m);
		pick(ms.size() - 1, -1);
		w->set_focus(fcap);
		fcap->select_all();
	};
	b_item->on_click = [&] {
		Row r = cur();
		int m = r.m >= 0 ? r.m : (int)ms.size() - 1;
		if (m < 0)
			return;
		MenuItem it;
		it.key = 0;
		it.caption = "New Item";
		it.name = unique_name("mnuItem", ms, nullptr);
		int at = r.m == m && r.i >= 0 ? r.i + 1 : (int)ms[m].items.size();
		ms[m].items.insert(ms[m].items.begin() + at, it);
		pick(m, at);
		w->set_focus(fcap);
		fcap->select_all();
	};
	b_line->on_click = [&] {
		Row r = cur();
		if (r.m < 0)
			return;
		MenuItem it;
		it.key = 0;
		int at = r.i >= 0 ? r.i + 1 : (int)ms[r.m].items.size();
		ms[r.m].items.insert(ms[r.m].items.begin() + at, it);
		pick(r.m, at);
	};
	b_del->on_click = [&] {
		Row r = cur();
		if (r.m < 0)
			return;
		if (r.i < 0) {
			if (!ms[r.m].items.empty() && !ask_yes("Delete the menu \"" + ms[r.m].title + "\" and its items?", "Cancel", "Delete"))
				return;
			ms.erase(ms.begin() + r.m);
			pick(r.m < (int)ms.size() ? r.m : (int)ms.size() - 1, -1);
		} else {
			ms[r.m].items.erase(ms[r.m].items.begin() + r.i);
			int n = ms[r.m].items.size();
			pick(r.m, n ? (r.i < n ? r.i : n - 1) : -1);
		}
	};
	auto move = [&](int d) {
		Row r = cur();
		if (r.m < 0)
			return;
		if (r.i < 0) {
			int t = r.m + d;
			if (t < 0 || t >= (int)ms.size())
				return;
			std::swap(ms[r.m], ms[t]);
			pick(t, -1);
		} else {
			int t = r.i + d;
			if (t < 0 || t >= (int)ms[r.m].items.size())
				return;
			std::swap(ms[r.m].items[r.i], ms[r.m].items[t]);
			pick(r.m, t);
		}
	};
	b_up->on_click = [&] { move(-1); };
	b_down->on_click = [&] { move(1); };
	int result = -1;
	auto valid = [&]() {
		for (Menu &m : ms)
			for (MenuItem &it : m.items) {
				if (it.name.empty())
					continue;
				if (!valid_name(it.name)) {
					say("\"" + it.name + "\" can't be a name: letters, digits and _, starting with a letter.");
					return false;
				}
				if (it.name != unique_name(it.name, ms, &it)) {
					say("Two things are called " + it.name + ".");
					return false;
				}
			}
		return true;
	};
	string code_to;
	done->on_click = [&] { if (valid()) result = 1; };
	b_code->on_click = [&] {
		MenuItem *it = item();
		if (it && valid()) {
			code_to = it->name;
			result = 1;
		}
	};
	w->on_close = [&] { result = valid() ? 1 : -1; return result == 1; };
	l->select(0);
	show();
	if (ms.empty())
		w->set_focus(b_menu);
	app.run_until([&] { return result >= 0 || w->closed; });
	if (code_ed)
		prj.code = code_ed->text;
	for (Menu &m : ms)		// (renamed: its function too)
		for (MenuItem &it : m.items) {
			if (!it.was.empty() && it.was != it.name) {
				string a = "function " + it.was + "_Click(", b2 = "function " + it.name + "_Click(";
				size_t p = prj.code.find(a);
				if (p != string::npos)
					prj.code.replace(p, a.size(), b2);
			}
			it.was.clear();
		}
	prj.menus = ms;
	changed();
	if (code_ed) {
		code_ed->set(prj.code);
		code_objs_fill();
	}
	w->close();
	delete w;
	if (!code_to.empty())
		code_goto(code_to + "_Click", "", true);
}

// ---- running ----

static void run_start()
{
	if (runner.running())
		return;
	if (code_ed)
		prj.code = code_ed->text;
	design_close();
	outs.clear();
	if (outl)
		outl->changed();
	string err;
	int line;
	if (!runner.start(prj, design_x, design_y, err, line)) {
		design_open();
		if (line)
			code_goto_line(line);
		say((line ? "Line " + std::to_string(line) + ": " : string()) + err);
		return;
	}
	title_tools();
}

static void run_stop()
{
	if (runner.running())
		runner.stop();
}

// ---- files ----

static bool save_to(const string &path)
{
	if (code_ed)
		prj.code = code_ed->text;
	string s = prj.save();
	FILE *f = fopen(path.c_str(), "w");
	if (!f || fwrite(s.data(), 1, s.size(), f) != s.size()) {
		if (f)
			fclose(f);
		say("Couldn't save " + path + ".");
		return false;
	}
	fclose(f);
	prj_path = path;
	dirty = false;
	title_tools();
	return true;
}

static bool save_as()
{
	string n = prj_path.empty() ? "My Program" : prj_name();
	if (!ask_text("Save the project as:", n, "Save") || n.empty())
		return false;
	for (char &c : n)
		if (c == '/')
			c = '-';
	string path = projects_dir() + "/" + n + ".vlu";
	struct stat st;
	if (path != prj_path && stat(path.c_str(), &st) == 0 &&
	    !ask_yes("There's already a project called " + n + ". Replace it?", "Cancel", "Replace"))
		return false;
	return save_to(path);
}

static bool save() { return prj_path.empty() ? save_as() : save_to(prj_path); }

static bool may_lose()
{
	if (!dirty)
		return true;
	if (ask_yes("Save the changes to " + prj_name() + " first?", "Don't Save", "Save"))
		return save();
	return true;
}

static bool read_file(const string &path, string &out)
{
	FILE *f = fopen(path.c_str(), "rb");
	if (!f)
		return false;
	char b[4096];
	size_t n;
	out.clear();
	while ((n = fread(b, 1, sizeof b, f)) > 0)
		out.append(b, n);
	fclose(f);
	return true;
}

static void project_shown()
{
	sel = -1;
	tool_set(0);
	if (formw) {
		design_close();
	}
	design_open();
	objects_fill();
	props_fill();
	if (code_ed) {
		code_ed->set(prj.code);
		code_objs_fill();
	}
	title_tools();
}

static bool open_path(const string &path)
{
	string text, err;
	Project p;
	if (!read_file(path, text)) {
		say("Couldn't open " + path + ".");
		return false;
	}
	if (!p.load(text, err)) {
		say(err);
		return false;
	}
	prj = p;
	prj_path = path;
	dirty = false;
	project_shown();
	return true;
}

// File > Open Project...: the projects folder's, its Examples' too
static void open_ask()
{
	if (!may_lose())
		return;
	string dir = projects_dir();
	vector<string> names, paths;
	auto scan = [&](const string &d, const string &pre) {
		DIR *dd = opendir(d.c_str());
		struct dirent *e;
		vector<string> v;
		while (dd && (e = readdir(dd))) {
			string n = e->d_name;
			if (n.size() > 4 && n.compare(n.size() - 4, 4, ".vlu") == 0)
				v.push_back(n.substr(0, n.size() - 4));
		}
		if (dd)
			closedir(dd);
		std::sort(v.begin(), v.end());
		for (const string &n : v) {
			names.push_back(pre + n);
			paths.push_back(d + "/" + n + ".vlu");
		}
	};
	scan(dir, "");
	scan(dir + "/Examples", "Examples: ");
	if (names.empty()) {
		say("There are no projects in " + dir + " yet.");
		return;
	}
	int W = 280, H = 220;
	Window *w = new Window(W, H, "Open Project");
	w->modal = true;
	new Label(w, 12, 8, W - 24, 18, "Open which project?");
	List *l = new List(w, 12, 28, W - 24, H - 76);
	l->count = [&] { return (int)names.size(); };
	l->cell = [&](int r, int) { return names[r]; };
	Button *ok = new Button(w, W - 14 - 74, H - 14 - 24, 74, 20, "Open", true);
	Button *no = new Button(w, ok->r.x - 16 - 66, H - 14 - 24, 66, 20, "Cancel");
	w->cancel = no;
	int result = -1;
	ok->on_click = [&] { if (l->cur >= 0) result = 1; };
	no->on_click = [&] { result = 0; };
	l->on_open = [&](int) { result = 1; };
	w->on_close = [&] { result = 0; return true; };
	l->select(0);
	w->set_focus(l);
	app.run_until([&] { return result >= 0 || w->closed; });
	int pick = l->cur;
	w->close();
	delete w;
	if (result == 1 && pick >= 0 && pick < (int)paths.size())
		open_path(paths[pick]);
}

static void new_project()
{
	if (!may_lose())
		return;
	prj = Project();
	prj_path.clear();
	dirty = false;
	project_shown();
}

// File > Make App...: VisualLua itself with the project after it
static void make_app()
{
	if (code_ed)
		prj.code = code_ed->text;
	string name = prj.form.get("Caption");
	if (name.empty())
		name = prj_name();
	if (const char *t = getenv("VLUA_NAME"))	// (a test's)
		name = t;
	else if (!ask_text("Make an app called:", name, "Make App") || name.empty())
		return;
	for (char &c : name)
		if (c == '/')
			c = '-';
	struct stat st;
	string dir = stat("/hd/Applications", &st) == 0 ? "/hd/Applications" : projects_dir();
	string path = dir + "/" + name;
	if (stat(path.c_str(), &st) == 0 && !ask_yes("There's already an app called " + name + ". Replace it?", "Cancel", "Replace"))
		return;
	string self;
	if (!read_file("/proc/self/exe", self) || self.size() < 8 || self.compare(self.size() - 8, 8, "NUGAPP1\n")) {
		say("Couldn't read VisualLua itself to make the app.");
		return;
	}
	self.erase(self.size() - 8);
	string p = prj.save();
	unsigned n = p.size();
	char len[4] = { (char)(n >> 24), (char)(n >> 16), (char)(n >> 8), (char)n };
	string out = self + p + string(len, 4) + "VLUAPROJ" + "NUGAPP1\n";
	int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0755);
	if (fd < 0 || write(fd, out.data(), out.size()) != (ssize_t)out.size()) {
		if (fd >= 0)
			close(fd);
		say("Couldn't write " + path + ".");
		return;
	}
	fchmod(fd, 0755);
	close(fd);
	say("Made \"" + name + "\" in " + (dir == "/hd/Applications" ? "Nugget HD's Applications folder" : dir) +
	      ". Open it from there.");
}

// ---- a made app: the project after VisualLua's own bytes ----

static bool embedded(string &text)
{
	int fd = open("/proc/self/exe", O_RDONLY);
	if (fd < 0)
		return false;
	off_t end = lseek(fd, 0, SEEK_END);
	char t[20];
	bool ok = false;
	if (end > 20 && pread(fd, t, 20, end - 20) == 20 && !memcmp(t + 4, "VLUAPROJ", 8) && !memcmp(t + 12, "NUGAPP1\n", 8)) {
		unsigned n = (unsigned char)t[0] << 24 | (unsigned char)t[1] << 16 | (unsigned char)t[2] << 8 | (unsigned char)t[3];
		if ((off_t)n < end - 20) {
			text.resize(n);
			ok = pread(fd, &text[0], n, end - 20 - n) == (ssize_t)n;
		}
	}
	close(fd);
	return ok;
}

static int play(const string &text)
{
	Project p;
	string err;
	if (!p.load(text, err))
		return 1;
	if (!app.init(p.form.get("Caption")))
		return 1;
	nug_about(("" + p.form.get("Caption") + "\nMade with VisualLua.").c_str());
	runner.on_stopped = [] { exit(0); };
	runner.on_error = [](const string &m, int line) {
		say("This program stopped" + (line ? " at line " + std::to_string(line) : string()) + ":\n" + m);
		exit(1);
	};
	int line;
	if (!runner.start(p, -1, -1, err, line)) {
		say("This program's code has a mistake" + (line ? " at line " + std::to_string(line) : string()) + ":\n" + err);
		return 1;
	}
	app.run();
	return 0;
}

// (a test's steps, VLUA_TEST="open PATH;run;wait;...": each a second after the last)
static vector<string> steps;
static void step_next()
{
	if (steps.empty())
		return;
	string st = steps.front(), arg;
	steps.erase(steps.begin());
	size_t sp = st.find(' ');
	if (sp != string::npos) {
		arg = st.substr(sp + 1);
		st = st.substr(0, sp);
	}
	fprintf(stderr, "step: %s %s\n", st.c_str(), arg.c_str());
	if (st == "open") open_path(arg);
	else if (st == "run") run_start();
	else if (st == "stop") run_stop();
	else if (st == "code") code_open();
	else if (st == "add") {		// add TYPE X Y
		char t[32];
		int x, y;
		if (sscanf(arg.c_str(), "%31s %d %d", t, &x, &y) == 3 && type_named(t) > 0) {
			Ctl c = make_ctl(type_named(t), prj.new_name(type_named(t)));
			c.seti("Left", x);
			c.seti("Top", y);
			ctl_add(c);
		}
	} else if (st == "set") {	// set PROP VALUE (the one picked)
		size_t s2 = arg.find(' ');
		prop_set(arg.substr(0, s2), s2 == string::npos ? "" : arg.substr(s2 + 1));
	} else if (st == "pick") select_ctl(prj.find(arg));
	else if (st == "handler") {	// handler EVENT (the one picked's)
		const Ctl &c = cur_ctl();
		for (const Event &e : info(c.type).events)
			if (arg == e.name)
				code_goto(c.name() + "_" + e.name, e.args, true);
	} else if (st == "type") {
		if (code_ed)
			code_ed->replace_range(code_ed->caret, code_ed->caret, arg);
	} else if (st == "click") {	// click NAME (a running program's control)
		for (Runner::Obj *o : runner.objs)
			if (o->name == arg && o->w) {
				if (Button *b = dynamic_cast<Button *>(o->w))
					b->push();
			}
	} else if (st == "text") {	// text NAME WORDS (a running program's text box)
		size_t s2 = arg.find(' ');
		string n = arg.substr(0, s2), v = s2 == string::npos ? "" : arg.substr(s2 + 1);
		for (Runner::Obj *o : runner.objs)
			if (o->name == n && o->w)
				if (Field *f = dynamic_cast<Field *>(o->w))
					f->set(v);
	} else if (st == "key") {	// key K (the running form's KeyPress)
		string k = arg;
		runner.fire(prj.form.name() + "_KeyPress", [k] { lua_State *L = runner.L; lua_pushstring(L, k.c_str()); return 1; });
	} else if (st == "lua") {	// lua CODE (run in the running program: its print to dump)
		if (runner.L && luaL_dostring(runner.L, arg.c_str()) != LUA_OK) {
			fprintf(stderr, "lua: %s\n", lua_tostring(runner.L, -1));
			lua_pop(runner.L, 1);
		}
	} else if (st == "codepick") {	// codepick NAME (the code window's left pop-up, as chosen)
		code_open();
		vector<std::pair<string, int>> objs = code_objects();
		for (int i = 0; i < (int)objs.size(); i++)
			if (objs[i].first == arg) {
				code_obj->value = i;
				code_obj->on_change();
			}
	} else if (st == "menueditor") {
		menu_editor();
	} else if (st == "menu") {	// menu NAME (a running program's menu item chosen)
		runner.fire(arg + "_Click");
	} else if (st == "save") save_to(arg);
	else if (st == "make") {
		setenv("VLUA_NAME", arg.c_str(), 1);
		make_app();
	} else if (st == "dump") {
		fprintf(stderr, "%s", prj.save().c_str());
		for (const string &o : outs)
			fprintf(stderr, "out: %s\n", o.c_str());
	} else if (st == "quit")
		exit(0);
	app.after(1000, step_next);
}

int main()
{
	signal(SIGPIPE, SIG_IGN);
	string text;
	if (embedded(text))
		return play(text);
	if (!app.init("VisualLua"))
		return 1;
	nug_about(ABOUT);
	nug_help("VisualLua", HELP);

	// the Toolbox, the properties under it: at the screen's right
	int W = 172, H = 290;
	tools = new Window(W, H, "Toolbox", 0, 512 - W - 3, 40);
	struct { int type; const char **pic; } tb[] = {
		{ 0, IC_POINTER }, { T_LABEL, IC_LABEL }, { T_BUTTON, IC_BUTTON }, { T_TEXTBOX, IC_TEXTBOX },
		{ T_CHECKBOX, IC_CHECK }, { T_COMBOBOX, IC_COMBO }, { T_LISTBOX, IC_LIST }, { T_TEXTAREA, IC_AREA },
		{ T_TIMER, IC_TIMER }, { T_CANVAS, IC_CANVAS }, { T_WEB, IC_WEB } };
	for (int i = 0; i < 11; i++) {		// (six a row: the pointer and ten)
		ToolButton *b = new ToolButton(tools, 2 + (i % 6) * 28, 4 + (i / 6) * 24, tb[i].type, tb[i].pic);
		int t = tb[i].type;
		b->on_click = [t] { tool_set(t); };
		tbuttons.push_back(b);
	}
	tool_about = new Label(tools, 5, 54, W - 10, 16, "");
	objs_pop = new Popup(tools, 5, 72, W - 10, 20);
	objs_pop->on_change = [] { select_ctl(objs_pop->value - 1); };
	plist = new List(tools, 5, 96, W - 10, H - 96 - 30);
	plist->cols = { { 60, -1 }, { 0, -1 } };
	plist->count = [] { return (int)prow.size(); };
	plist->cell = [](int r, int c) { return c == 0 ? prow[r] : cur_ctl().get(prow[r]); };
	pfield = new Field(tools, 5, H - 26, W - 10, 20, 1024);
	plist->on_select = [] {
		int r = plist->cur;
		if (r >= 0 && r < (int)prow.size()) {
			pfield->set(cur_ctl().get(prow[r]));
			pfield->select_all();
		}
	};
	plist->on_open = [](int r) {	// (a true or false turned over; else typed)
		if (r < 0 || r >= (int)prow.size())
			return;
		if (prop_kind(cur_ctl().type, prow[r]) == K_BOOL)
			prop_set(prow[r], cur_ctl().getb(prow[r]) ? "false" : "true");
		else {
			tools->set_focus(pfield);
			pfield->select_all();
		}
	};
	pfield->on_enter = [] {
		int r = plist->cur;
		if (r >= 0 && r < (int)prow.size() && prop_set(prow[r], pfield->value()))
			tools->set_focus(plist);
	};
	tools->on_close = [] {
		if (runner.running()) {
			runner.stop();
			return false;
		}
		if (!may_lose())
			return false;
		exit(0);
		return true;
	};

	runner.on_print = out_add;
	runner.on_stopped = [] {
		title_tools();
		design_open();
	};
	runner.on_error = [](const string &m, int line) {
		title_tools();
		design_open();
		if (line)
			code_goto_line(line);
		say((line ? "Line " + std::to_string(line) + ": " : string()) + m);
	};

	int mf = NUG_FILE;
	int m_new = app.item(mf, "New Project", 'N', new_project);
	int m_open = app.item(mf, "Open Project...", 'O', open_ask);
	app.item(mf, "-", 0, NULL);
	int m_save = app.item(mf, "Save Project", 'S', [] { save(); });
	int m_saveas = app.item(mf, "Save Project As...", 0, [] { save_as(); });
	app.item(mf, "-", 0, NULL);
	int m_make = app.item(mf, "Make App...", 0, make_app);
	app.item(mf, "-", 0, NULL);
	int mv = app.menu("View");
	app.item(mv, "Code", 'K', code_open);
	app.item(mv, "Form", 'F', design_open);
	app.item(mv, "-", 0, NULL);
	int m_menus = app.item(mv, "Menu Editor...", 'E', menu_editor);
	int mr = app.menu("Run");
	int m_start = app.item(mr, "Start", 'R', run_start);
	int m_stop = app.item(mr, "Stop", '.', run_stop);
	// (while a program runs, its Command-keys its own: the project's
	// items off, theirs -- N, O, S, E -- free for its menus)
	app.on_menus = [=] {
		bool run = runner.running();
		app.enable(m_start, !run);
		app.enable(m_stop, run);
		for (int id : { m_make, m_new, m_open, m_save, m_saveas, m_menus })
			app.enable(id, !run);
	};
	app.on_quit = [] { if (tools->on_close()) app.quit(); };

	project_shown();
	dirty = false;
	tools->set_focus(plist);
	if (const char *t = getenv("VLUA_TEST")) {
		string all = t;
		size_t i = 0;
		while (i <= all.size()) {
			size_t e = all.find(';', i);
			if (e == string::npos)
				e = all.size();
			if (e > i)
				steps.push_back(all.substr(i, e - i));
			i = e + 1;
		}
		app.after(2000, step_next);
	}
	app.run();
	return 0;
}
