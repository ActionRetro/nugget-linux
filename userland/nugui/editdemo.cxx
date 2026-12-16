// editdemo.cxx: nugui's TextView and TextEdit (a test): a message above, an
// editor below; each key's time to handle and draw logged
#include "nugui.h"
#include <stdio.h>
using namespace nui;

int main()
{
	App &app = App::get();
	if (!app.init("Edit demo"))
		return 1;
	Window *w = new Window(480, 290, "nugui text", NUG_GROW);
	TextView *v = new TextView(w, 0, 0, 480, 130);
	vector<Para> ps;
	auto para = [&](std::initializer_list<Span> sp, int space = 4) { Para p; p.spans = sp; p.space = space; ps.push_back(p); };
	para({ { "Caf\xc3\xa9 Report", S_BOLD, "" } }, 0);
	para({ { "From: Ren\xc3\xa9 M\xc3\xbcller, about the ", 0, "" }, { "quarterly numbers", S_BOLD, "" },
	       { ". See ", 0, "" }, { "example.com/report", S_LINK, "https://example.com/report" },
	       { " for the whole of it, which is long enough to wrap around the edge of the view at least once or twice.", 0, "" } });
	Para q; q.space = 4; q.spans.push_back(Span{ "> a quoted line from before, kept as it was", S_QUOTE, "" }); ps.push_back(q);
	Para r; r.rule = true; r.space = 4; ps.push_back(r);
	para({ { "int main() { return 0; }", S_MONO, "" } });
	for (int i = 0; i < 12; i++)
		para({ { "More text, line " + std::to_string(i) + ", to scroll by.", 0, "" } });
	v->set(ps);
	Label *st = new Label(w, 4, 132, 470, 16, "");
	v->on_link = [st](const string &l) { st->set("Link: " + l); };
	TextEdit *e = new TextEdit(w, 0, 150, 480, 140);
	e->anchor = A_ALL;
	e->set("Dear Ren\xc3\xa9,\n\nThanks for the report.\n");
	static long long last;
	static int n;
	e->on_change = [] {
		long long t = now_ms();
		if (last && t - last < 2000)
			fprintf(stderr, "key %d: %lld ms since the last\n", n, t - last);
		last = t;
		n++;
	};
	w->set_focus(e);
	app.run();
	return 0;
}
