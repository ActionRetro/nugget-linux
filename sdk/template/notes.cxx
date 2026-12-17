// notes.cxx: a small native app for the 68030 Macs (the SE/30) -- start here.
//
// A list of notes: type one in the field and press Add (or Return), pick
// one and press Delete. Notes > Clear All empties the list, after asking.
// It shows the pieces most nugui apps need: a window of controls that
// follow its resizing, a default button, a list (W and S move in it, as
// the arrows do), a menu of its own with Command-keys, items turned on and
// off, an alert, About and Help, and a file kept between runs.
//
// Build:   sdk/build.sh --030 Notes sdk/template/notes.cxx
// Disk:    sdk/mkdisk.py notes.dsk Notes
//
// nugui is C++ on the desktop's SDK: userland/nugui/README.md and nugui.h.
// Every control draws only what changed; you never draw a window yourself.
#include "nugui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

using namespace nui;

static vector<string> notes;
static string path;		// (where they're kept)

static void load()
{
	FILE *f = fopen(path.c_str(), "r");
	char line[256];
	while (f && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\n")] = 0;
		notes.push_back(line);
	}
	if (f)
		fclose(f);
}

static void save()
{
	FILE *f = fopen(path.c_str(), "w");
	for (size_t i = 0; f && i < notes.size(); i++)
		fprintf(f, "%s\n", notes[i].c_str());
	if (f)
		fclose(f);
}

int main()
{
	App &app = App::get();
	if (!app.init("Notes"))
		return 1;		// (not started by the desktop)
	nug_about("Notes 1.0\nA nugui app to start from.");
	nug_help("Notes", "Notes\nType a note and press Add. Pick one and press Delete.\n"
		 "W and S (or the arrows) move in the list.");
	// (Nugget HD's own folder for settings, else your home)
	path = access("/hd/NugPrefs", F_OK) == 0 ? "/hd/NugPrefs/Notes"
						  : string(getenv("HOME") ? getenv("HOME") : "/root") + "/.notes";
	load();

	// the window: NUG_GROW gives it a size box
	int W = 320, H = 220;
	Window *w = new Window(W, H, "Notes", NUG_GROW);
	nug_min_size(w->id, 240, 140);
	Field *field = new Field(w, 8, 8, W - 16 - 60, 20);
	Button *add = new Button(w, W - 64, 8, 56, 20, "Add", true);	// (true: the default, ringed)
	List *list = new List(w, 8, 36, W - 16, H - 36 - 34);
	Button *del = new Button(w, 8, H - 28, 64, 20, "Delete");
	Label *count = new Label(w, 84, H - 28, W - 92, 20, "", 1);	// (1: right-aligned)

	// how each follows a resize: its edges anchored to the window's
	field->anchor = A_LEFT | A_RIGHT | A_TOP;
	add->anchor = A_RIGHT | A_TOP;
	list->anchor = A_ALL;
	del->anchor = A_LEFT | A_BOTTOM;
	count->anchor = A_LEFT | A_RIGHT | A_BOTTOM;

	// the list asks for its rows as it draws them
	list->count = [] { return (int)notes.size(); };
	list->cell = [](int row, int) { return notes[row]; };

	auto changed = [=] {
		list->changed();
		count->set(std::to_string(notes.size()) + (notes.size() == 1 ? " note" : " notes"));
		save();
	};
	add->on_click = [=] {
		if (field->value().empty())
			return;
		notes.push_back(field->value());
		field->set("");
		changed();
		list->select(notes.size() - 1);
	};
	auto remove = [=] {
		int r = list->cur;
		if (r < 0 || r >= (int)notes.size())
			return;
		notes.erase(notes.begin() + r);
		list->sel.clear();
		list->cur = -1;
		changed();
	};
	del->on_click = remove;
	list->on_key = [=](const KeyEv &k) {	// (the list's own keys: Delete)
		if (k.key == K_DELETE || k.key == K_BACKSPACE) {
			remove();
			return true;
		}
		return false;
	};

	// a menu of our own; each item says what it does when chosen
	int m = app.menu("Notes");
	int m_del = app.item(m, "Delete Note", 'D', remove);
	app.item(m, "-", 0, NULL);
	app.item(m, "Clear All...", 0, [=] {
		if (!notes.empty() && ask("Delete every note?", "Cancel", "Delete All")) {
			notes.clear();
			list->sel.clear();
			list->cur = -1;
			changed();
		}
	});
	// (before each wait: what's on, as things are now)
	app.on_menus = [=, &app] {
		bool picked = list->cur >= 0 && list->picked(list->cur);
		app.enable(m_del, picked);
		del->enable(picked);
	};
	w->on_close = [] { exit(0); return true; };

	changed();
	w->set_focus(field);
	app.run();
	return 0;
}
