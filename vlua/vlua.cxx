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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <signal.h>
#include <algorithm>
#include <sys/stat.h>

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
	"Fill, Point, Text, Cls. print() writes below the code. The keys: Delete deletes what's\n"
	"picked, the arrows (or W, A, S, D) move it, Tab picks the next.";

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
	if (c.type == T_TIMER)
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
		bool timer = prj.ctls[sel].type == T_TIMER;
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
		bool timer = prj.ctls[sel].type == T_TIMER;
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
		if (band.w >= 8 && band.h >= 8 && tool != T_TIMER) {	// (else: a click, its own size)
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

static void code_events_fill()
{
	int o = code_obj->value;
	const Ctl &c = o <= 0 ? prj.form : prj.ctls[o - 1];
	vector<string> v;
	for (const Event &e : info(c.type).events)
		v.push_back(e.name);
	code_ev->set_items(v, -1);
}

static void code_objs_fill()
{
	vector<string> v = { prj.form.name() };
	for (const Ctl &c : prj.ctls)
		v.push_back(c.name());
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
	code_obj->on_change = code_events_fill;
	code_ev->on_change = [] {
		int o = code_obj->value, e = code_ev->value;
		const Ctl &c = o <= 0 ? prj.form : prj.ctls[o - 1];
		const TypeInfo &t = info(c.type);
		if (e >= 0 && e < (int)t.events.size())
			code_goto(c.name() + "_" + t.events[e].name, t.events[e].args, true);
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
	// (the caret at the body's first line's end)
	size_t nl = code_ed->text.find('\n', at);
	size_t body_end = nl == string::npos ? code_ed->text.size() : code_ed->text.find('\n', nl + 1);
	if (body_end == string::npos)
		body_end = code_ed->text.size();
	code_ed->select(body_end, body_end);
	codew->set_focus(code_ed);
}

static void code_goto_line(int line)
{
	code_open();
	int a = line_start(code_ed->text, line);
	size_t e = code_ed->text.find('\n', a);
	code_ed->select(a, e == string::npos ? code_ed->text.size() : e);
	codew->set_focus(code_ed);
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
		{ T_TIMER, IC_TIMER }, { T_CANVAS, IC_CANVAS } };
	for (int i = 0; i < 10; i++) {
		ToolButton *b = new ToolButton(tools, 16 + (i % 5) * 28, 4 + (i / 5) * 24, tb[i].type, tb[i].pic);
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
	app.item(mf, "New Project", 'N', new_project);
	app.item(mf, "Open Project...", 'O', open_ask);
	app.item(mf, "-", 0, NULL);
	app.item(mf, "Save Project", 'S', [] { save(); });
	app.item(mf, "Save Project As...", 0, [] { save_as(); });
	app.item(mf, "-", 0, NULL);
	int m_make = app.item(mf, "Make App...", 0, make_app);
	app.item(mf, "-", 0, NULL);
	int mv = app.menu("View");
	app.item(mv, "Code", 'K', code_open);
	app.item(mv, "Form", 'F', design_open);
	int mr = app.menu("Run");
	int m_start = app.item(mr, "Start", 'R', run_start);
	int m_stop = app.item(mr, "Stop", '.', run_stop);
	app.on_menus = [m_make, m_start, m_stop] {
		bool run = runner.running();
		app.enable(m_start, !run);
		app.enable(m_stop, run);
		app.enable(m_make, !run);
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
