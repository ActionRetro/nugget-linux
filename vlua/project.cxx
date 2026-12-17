// project.cxx: VisualLua's project (project.h)
#include "project.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

namespace vl {

static vector<Prop> props(std::initializer_list<Prop> own, bool geom = true, bool ev = true)
{
	// (a list here, not a global: the types may be asked for before this
	// file's globals are made -- a global Project's in another file)
	static const Prop GEOM[] = { { "Left", K_INT }, { "Top", K_INT }, { "Width", K_INT }, { "Height", K_INT } };
	vector<Prop> v = { { "Name", K_STR } };
	v.insert(v.end(), own.begin(), own.end());
	if (geom)
		v.insert(v.end(), GEOM, GEOM + 4);
	if (ev) {
		v.push_back({ "Enabled", K_BOOL });
		v.push_back({ "Visible", K_BOOL });
	}
	return v;
}

static const vector<TypeInfo> &types()
{
	static const vector<TypeInfo> t = {
		{ "Form", 300, 200, { { "Name", K_STR }, { "Caption", K_STR }, { "Width", K_INT }, { "Height", K_INT } },
		  { { "Load", "" }, { "KeyPress", "key" }, { "Unload", "" } }, "The window itself" },
		{ "Label", 80, 16, props({ { "Caption", K_STR }, { "Align", K_ALIGN }, { "Bold", K_BOOL } }),
		  { { "Click", "" } }, "Words on the form" },
		{ "Button", 72, 20, props({ { "Caption", K_STR }, { "Default", K_BOOL } }),
		  { { "Click", "" } }, "A button to click" },
		{ "TextBox", 120, 20, props({ { "Text", K_STR }, { "Password", K_BOOL } }),
		  { { "Change", "" }, { "Enter", "" } }, "A line of text to type" },
		{ "CheckBox", 120, 16, props({ { "Caption", K_STR }, { "Value", K_BOOL } }),
		  { { "Click", "" } }, "A box to check" },
		{ "ComboBox", 120, 20, props({ { "Items", K_ITEMS }, { "ListIndex", K_INT } }),
		  { { "Change", "" } }, "A pop-up menu of choices" },
		{ "ListBox", 120, 80, props({ { "Items", K_ITEMS }, { "ListIndex", K_INT } }),
		  { { "Click", "" }, { "DblClick", "" } }, "A list to pick from" },
		{ "TextArea", 160, 80, props({ { "Text", K_STR } }),
		  { { "Change", "" } }, "Lines of text to type" },
		{ "Timer", 24, 24, { { "Name", K_STR }, { "Interval", K_INT }, { "Enabled", K_BOOL }, { "Left", K_INT }, { "Top", K_INT } },
		  { { "Timer", "" } }, "Runs code every Interval ms (not seen)" },
		{ "Canvas", 120, 80, props({}),
		  { { "MouseDown", "x, y" }, { "MouseMove", "x, y" }, { "MouseUp", "x, y" } }, "A picture to draw on" },
		{ "Web", 24, 24, { { "Name", K_STR }, { "Left", K_INT }, { "Top", K_INT } },
		  { { "Done", "text, status" }, { "Error", "message" } }, "Gets web pages, APIs' answers (not seen)" },
		{ "MenuItem", 0, 0, { { "Name", K_STR }, { "Caption", K_STR } },
		  { { "Click", "" } }, "A menu's item (Tools > Menu Editor)" },
	};
	return t;
}

const TypeInfo &info(int type) { return types()[type >= 0 && type < T_COUNT ? type : 0]; }

int type_named(const string &name)
{
	for (int i = 0; i < T_COUNT; i++)
		if (name == types()[i].name)
			return i;
	return -1;
}

Kind prop_kind(int type, const string &prop)
{
	for (const Prop &p : info(type).props)
		if (prop == p.name)
			return p.kind;
	return K_STR;
}

string Ctl::get(const string &k) const
{
	std::map<string, string>::const_iterator i = p.find(k);
	return i == p.end() ? "" : i->second;
}

int Ctl::geti(const string &k) const { return atoi(get(k).c_str()); }
bool Ctl::getb(const string &k) const { return get(k) == "true"; }

Ctl make_ctl(int type, const string &name)
{
	Ctl c;
	c.type = type;
	const TypeInfo &t = info(type);
	for (const Prop &p : t.props)
		c.p[p.name] = p.kind == K_INT ? "0" : p.kind == K_BOOL ? "false" : p.kind == K_ALIGN ? "left" : "";
	c.set("Name", name);
	c.seti("Width", t.w);
	c.seti("Height", t.h);
	if (t.props.size() > 1) {
		c.set("Enabled", "true");
		c.set("Visible", "true");
	}
	switch (type) {
	case T_FORM: c.set("Caption", name); break;
	case T_LABEL: case T_BUTTON: case T_CHECKBOX: c.set("Caption", name); break;
	case T_TIMER: c.seti("Interval", 1000); c.set("Enabled", "true"); break;
	}
	return c;
}

vector<string> split_items(const string &s)
{
	vector<string> v;
	if (s.empty())
		return v;
	size_t i = 0;
	for (;;) {
		size_t e = s.find('|', i);
		v.push_back(s.substr(i, e == string::npos ? string::npos : e - i));
		if (e == string::npos)
			break;
		i = e + 1;
	}
	return v;
}

string join_items(const vector<string> &v)
{
	string s;
	for (size_t i = 0; i < v.size(); i++)
		s += (i ? "|" : "") + v[i];
	return s;
}

Project::Project()
{
	form = make_ctl(T_FORM, "Form1");
	form.set("Caption", "Form1");
}

int Project::find(const string &name) const
{
	for (size_t i = 0; i < ctls.size(); i++)
		if (ctls[i].name() == name)
			return i;
	return -1;
}

bool Project::name_used(const string &name) const
{
	if (name == form.name() || name == "Form" || find(name) >= 0)
		return true;
	for (const Menu &m : menus)
		for (const MenuItem &it : m.items)
			if (it.name == name)
				return true;
	return false;
}

string Project::new_name(int type) const
{
	for (int n = 1;; n++) {
		string s = info(type).name + std::to_string(n);
		if (!name_used(s))
			return s;
	}
}

static const char *KEYWORDS[] = { "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
				  "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then",
				  "true", "until", "while", 0 };

bool valid_name(const string &s)
{
	if (s.empty() || s.size() > 40 || !(isalpha((unsigned char)s[0]) || s[0] == '_'))
		return false;
	for (char c : s)
		if (!isalnum((unsigned char)c) && c != '_')
			return false;
	for (int i = 0; KEYWORDS[i]; i++)
		if (s == KEYWORDS[i])
			return false;
	return true;
}

// ---- the file ----

static string quote(const string &s)
{
	string r = "\"";
	for (char c : s) {
		if (c == '"' || c == '\\')
			r += '\\';
		if (c == '\n') {
			r += "\\n";
			continue;
		}
		r += c;
	}
	return r + "\"";
}

static string props_text(const Ctl &c)
{
	string r;
	for (const Prop &p : info(c.type).props) {
		if (!strcmp(p.name, "Name"))
			continue;
		string v = c.get(p.name);
		r += string(" ") + p.name + "=" + (p.kind == K_INT || p.kind == K_BOOL ? v : quote(v));
	}
	return r;
}

string Project::save() const
{
	string s = "VisualLua 1\n";
	s += "form " + form.name() + props_text(form) + "\n";
	for (const Ctl &c : ctls)
		s += string("ctl ") + info(c.type).name + " " + c.name() + props_text(c) + "\n";
	for (const Menu &m : menus) {
		s += "menu Title=" + quote(m.title) + "\n";
		for (const MenuItem &it : m.items)
			if (it.name.empty())
				s += "line\n";
			else
				s += "item " + it.name + " Caption=" + quote(it.caption) +
				     (it.key ? string(" Key=") + it.key : string()) + "\n";
	}
	s += "code\n" + code;
	if (!code.empty() && code[code.size() - 1] != '\n')
		s += "\n";
	return s;
}

// a line's words: bare, or key=value (the value quoted or bare)
static bool parse_line(const string &l, vector<string> &words, std::map<string, string> &kv)
{
	size_t i = 0;
	while (i < l.size()) {
		while (i < l.size() && l[i] == ' ')
			i++;
		if (i >= l.size())
			break;
		size_t s = i;
		while (i < l.size() && l[i] != ' ' && l[i] != '=')
			i++;
		string w = l.substr(s, i - s);
		if (i < l.size() && l[i] == '=') {
			i++;
			string v;
			if (i < l.size() && l[i] == '"') {
				i++;
				while (i < l.size() && l[i] != '"') {
					if (l[i] == '\\' && i + 1 < l.size()) {
						i++;
						v += l[i] == 'n' ? '\n' : l[i];
					} else
						v += l[i];
					i++;
				}
				if (i >= l.size())
					return false;
				i++;
			} else {
				size_t vs = i;
				while (i < l.size() && l[i] != ' ')
					i++;
				v = l.substr(vs, i - vs);
			}
			kv[w] = v;
		} else
			words.push_back(w);
	}
	return true;
}

bool Project::load(const string &text, string &err)
{
	Project p;
	size_t i = 0;
	int lineno = 0;
	bool code = false, head = false;
	while (i < text.size()) {
		size_t e = text.find('\n', i);
		string l = text.substr(i, e == string::npos ? string::npos : e - i);
		i = e == string::npos ? text.size() : e + 1;
		lineno++;
		if (code) {
			p.code += l + "\n";
			continue;
		}
		if (!l.empty() && l[l.size() - 1] == '\r')
			l.erase(l.size() - 1);
		if (!head) {
			if (l.compare(0, 10, "VisualLua ")) {
				err = "This isn't a VisualLua project.";
				return false;
			}
			head = true;
			continue;
		}
		if (l == "code") {
			code = true;
			continue;
		}
		if (l.empty())
			continue;
		vector<string> w;
		std::map<string, string> kv;
		if (!parse_line(l, w, kv)) {
			err = "Line " + std::to_string(lineno) + " isn't finished (a quote left open).";
			return false;
		}
		if (w.size() == 1 && w[0] == "menu") {
			Menu m;
			m.title = kv["Title"];
			p.menus.push_back(m);
			continue;
		}
		if (!w.empty() && (w[0] == "item" || w[0] == "line") && !p.menus.empty()) {
			MenuItem it;
			it.key = 0;
			if (w[0] == "item" && w.size() == 2) {
				it.name = w[1];
				it.caption = kv["Caption"];
				if (!kv["Key"].empty())
					it.key = toupper((unsigned char)kv["Key"][0]);
			}
			p.menus.back().items.push_back(it);
			continue;
		}
		Ctl c;
		if (w.size() == 2 && w[0] == "form")
			c = make_ctl(T_FORM, w[1]);
		else if (w.size() == 3 && w[0] == "ctl" && type_named(w[1]) > 0 && type_named(w[1]) != T_MENUITEM)
			c = make_ctl(type_named(w[1]), w[2]);
		else {
			err = "Line " + std::to_string(lineno) + " isn't understood: " + l;
			return false;
		}
		for (auto &k : kv)
			c.p[k.first] = k.second;
		if (c.type == T_FORM)
			p.form = c;
		else
			p.ctls.push_back(c);
	}
	if (!head) {
		err = "This isn't a VisualLua project.";
		return false;
	}
	*this = p;
	return true;
}

// ---- the code ----

int find_handler(const string &code, const string &fname)
{
	string pat = "function " + fname;
	size_t i = 0;
	while ((i = code.find(pat, i)) != string::npos) {
		size_t k = i + pat.size();
		while (k < code.size() && code[k] == ' ')
			k++;
		bool start = i == 0 || code[i - 1] == '\n';
		if (start && k < code.size() && code[k] == '(')
			return i;
		i = k;
	}
	return -1;
}

string stub(const string &fname, const char *args)
{
	return "function " + fname + "(" + args + ")\n\t\nend\n";
}

int line_start(const string &text, int line)
{
	int p = 0;
	for (int l = 1; l < line; l++) {
		size_t e = text.find('\n', p);
		if (e == string::npos)
			return text.size();
		p = e + 1;
	}
	return p;
}

}  // namespace vl
