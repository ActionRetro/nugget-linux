/*
 * NugEdit's main, as an app (mknugedit.py puts it in place of nugdesk's
 * nugedit()): the desktop's events to its windows -- a click, a drag, a
 * key to the window in front (or the modal one: an alert, a dialog), a
 * menu tracked while held -- and a document's close box asking first.
 */
/* ---- the app: events to the windows ---- */

static void tick_all(void)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops->tick) {
			struct win *w = wins[i];

			w->ops->tick(w);
			if (!win_known(w))	/* (closed) */
				i--;
		}
}

/* something held that goes on (a drag's selection, the scroll bar) */
static int busy(void)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &ne_ops) {
			struct ed *e = wins[i]->data;

			if (e->sel_drag || e->sb_held)
				return 1;
		}
	return 0;
}

/*
 * The menu bar's (the SDK's): File and Edit, from NugEdit's own tables,
 * ids 0x100 + menu << 6 + item; Close, Undo, Cut, Copy, Paste and Clear the
 * standard ones (Close the desktop's: as the close box). On or off as
 * NugEdit's own menus had them, before each wait.
 */
#define MID(t, i)	(0x100 + ((t) << 6) + (i))

static int std_of(int t, int i)
{
	if (!t)
		return i == F_CLOSE ? NUG_MCLOSE : 0;
	switch (i) {
	case E_UNDO: return NUG_MUNDO;
	case E_CUT: return NUG_MCUT;
	case E_COPY: return NUG_MCOPY;
	case E_PASTE: return NUG_MPASTE;
	case E_CLEAR: return NUG_MCLEAR;
	}
	return 0;
}

static void menus_make(void)
{
	int t, i;

	for (t = 0; t < 2; t++)
		for (i = 0; i < (t ? E_N : F_N); i++) {
			const char *l = t ? edit_items[i] : file_items[i];

			if (!t && i == F_CLOSE)
				continue;	/* (the SDK's: Close, then Quit) */
			nug_item(t ? NUG_EDIT : NUG_FILE, l[0] ? l : "-",
				 std_of(t, i) ? std_of(t, i) : MID(t, i),
				 t ? edit_keys[i] : file_keys[i]);
		}
}

static void menus_now(void)
{
	struct win *w = front_w;
	int i, sel;

	if (!w || !win_known(w) || w->ops != &ne_ops)
		return;
	ne_use(w);
	sel = E->cur != E->anchor;
	nug_item_enable(MID(0, F_PRINT), LEN > 0);
	for (i = 0; i < E_N; i++) {
		int en = 1;

		if (!edit_items[i][0])
			continue;
		if (i == E_UNDO)
			en = E->curop > 0;
		else if (i == E_REDO)
			en = E->curop < E->nops;
		else if (i == E_CUT || i == E_COPY || i == E_CLEAR)
			en = sel;
		else if (i == E_PASTE)
			en = clip_size() > 0;
		else if (i == E_ALL)
			en = LEN > 0;
		else if (i == E_AGAIN)
			en = E->find_s[0] != 0;
		nug_item_enable(std_of(1, i) ? std_of(1, i) : MID(1, i), en);
	}
}

static void menu_chosen(struct win *w, int id)
{
	int t = -1, i = 0;

	if (id >= MID(0, 0) && id < MID(2, 0)) {
		t = (id - MID(0, 0)) >> 6;
		i = (id - MID(0, 0)) & 63;
	} else
		for (i = 0; i < E_N; i++)
			if (std_of(1, i) == id) {
				t = 1;
				break;
			}
	if (t < 0 || !w || !win_known(w) || w->ops != &ne_ops)
		return;
	ne_use(w);
	front_w = w;
	do_cmd(t, i);
}

int main(int argc, char **argv)
{
	struct nug_event e;
	int r;

	if (nug_init() < 0)
		return 1;
	/* (the application menu's About) */
	nug_about("NugEdit\n"
		  "A text editor. Part of Nugget Linux.");
	font_h = nug_font_h(NUG_SYSTEM);
	/* a file to open -- a Unix path, or the ProFile's (ProFile:folder:name,
	 * drive 0: through the desktop's helper) -- or a new document */
	if (argc > 1 && argv[1][0] != '/' && strchr(argv[1], ':'))
		nugedit_open(0, argv[1]);
	else
		nugedit_open(-1, argc > 1 ? argv[1] : NULL);
	menus_make();
	while (nwins && (flush_redraws(), menus_now(), (r = nug_event(&e, busy() ? 80 : -1))) >= 0) {
		struct win *w, *m;

		if (r == 0) {
			tick_all();
			continue;
		}
		w = by_id(e.win);
		m = modal_w();
		switch (e.type) {
		case NUG_MENU:		/* (from the menu bar, or its Command-key) */
			if (m) {
				nug_beep();	/* (the dialog first) */
				break;
			}
			menu_chosen(w ? w : front_w, e.x);
			break;
		case NUG_DOWN:
			if (!w)
				break;
			if (om.w) {		/* (a menu left open: this click chooses, or not) */
				menu_done(e.x, e.y, 1);
				break;
			}
			if (m && w != m) {
				nug_beep();
				break;
			}
			front_w = w;
			mx = e.x;
			my = e.y;
			button = 1;
			if (w->ops->click)
				w->ops->click(w, e.x, e.y, e.clicks == 2);
			break;
		case NUG_DRAG:
			mx = e.x;
			my = e.y;
			if (om.w && w == om.w)
				menu_track(e.x, e.y);
			else
				tick_all();
			break;
		case NUG_UP:
			mx = e.x;
			my = e.y;
			button = 0;
			if (om.w && w == om.w && !om.sticky)
				menu_done(e.x, e.y, 0);
			else if (w && w->ops->up && (!m || w == m))
				w->ops->up(w, e.x, e.y);
			break;
		case NUG_KEY:
			if (om.w)
				break;
			if (m)
				w = m;
			else if (!w)
				w = front_w;
			if (!w || !w->ops->key)
				break;
			if (w->ops == &ne_ops) {	/* (a document takes them in bursts) */
				w->ops->key(w, e.key, e.n);
				break;
			}
			/* the others a key at a time (an escape sequence whole) */
			for (r = 0; r < e.n && win_known(w); ) {
				int u = 1;

				if (e.key[r] == 033 && r + 2 < e.n && e.key[r + 1] == '[')
					u = r + 3 < e.n && e.key[r + 3] == '~' ? 4 : 3;
				else if (e.key[r] == 033 && r + 1 < e.n)
					u = 2;
				w->ops->key(w, e.key + r, u);
				r += u;
			}
			break;
		case NUG_SIZE:
			if (!w)
				break;
			w->w = e.x;
			w->h = e.y;
			if (w->ops->resized)
				w->ops->resized(w);
			win_redraw(w);
			break;
		case NUG_EXPOSE:
			if (w) {
				w->shown = 1;
				if (w->ops == &ne_ops) {	/* (its rows as shown: none yet) */
					ne_use(w);
					if (e.x == 0 && e.y == 0 && e.x1 >= w->w && e.y1 >= w->h)
						ne_invalidate();
				}
				do_draw(w, R(e.x, e.y, e.x1, e.y1));
			}
			break;
		case NUG_CLOSED:
			if (!w)
				break;
			if (e.x == 1) {		/* asked (a document): it may say no */
				if (w->ops == &ne_ops && !m) {
					ne_use(w);
					front_w = w;
					may_close(then_close);
				}
				break;
			}
			w->id = -1;		/* (gone already) */
			win_close(w);
			break;
		}
	}
	return 0;
}
