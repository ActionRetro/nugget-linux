// demo.cxx: nugui's controls, all in one window (a test)
#include "nugui.h"
#include <stdio.h>
using namespace nui;

int main()
{
	App &app = App::get();
	if (!app.init("Demo"))
		return 1;
	Window *w = new Window(400, 260, "nugui demo", NUG_GROW);
	new Label(w, 12, 12, 70, 20, "Name:", 1);
	Field *name = new Field(w, 88, 12, 200, 20);
	name->set("Ren\xc3\xa9 M\xc3\xbcller");
	new Label(w, 12, 38, 70, 20, "Password:", 1);
	Field *pw = new Field(w, 88, 38, 200, 20);
	pw->secret = true;
	new Label(w, 12, 64, 70, 20, "Protocol:", 1);
	Popup *p = new Popup(w, 88, 64, 140, 20);
	p->set_items({ "FTP", "FTPS", "FTPS (implicit)", "SFTP" }, 3);
	Check *c = new Check(w, 84, 90, 220, 20, "Check the certificate", true);
	static vector<string> rows;
	for (int i = 0; i < 60; i++) {
		char b[64];
		snprintf(b, sizeof b, "file-%02d.txt", i);
		rows.push_back(b);
	}
	List *l = new List(w, 12, 116, 376, 100, true);
	l->cols = { { 260, -1 }, { 0, 1 } };
	l->count = [] { return (int)rows.size(); };
	l->cell = [](int r, int col) { return col == 0 ? rows[r] : std::to_string(r * 1234) + " B"; };
	l->bold = [](int r) { return r % 5 == 0; };
	l->anchor = A_ALL;
	Label *st = new Label(w, 12, 232, 200, 18, "Ready.");
	st->anchor = A_LEFT | A_BOTTOM;
	Button *ok = new Button(w, 320, 230, 64, 20, "OK", true);
	ok->anchor = A_RIGHT | A_BOTTOM;
	Button *cancel = new Button(w, 240, 230, 64, 20, "Cancel");
	cancel->anchor = A_RIGHT | A_BOTTOM;
	w->cancel = cancel;
	ok->on_click = [=] { alert("Hello, " + name->value() + ".\nProtocol: " + p->text() + (c->on ? ", checked." : ".")); };
	cancel->on_click = [&app] { if (ask("Quit the demo?", "Cancel", "Quit")) app.quit(); };
	l->on_open = [=](int r) { st->set("Opened " + rows[r]); };
	l->on_select = [=] { st->set(std::to_string(l->picked_rows().size()) + " picked"); };
	w->set_focus(name);
	app.run();
	return 0;
}
