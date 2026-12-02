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

int main(int argc, char **argv)
{
	struct nug_event e;
	int r;

	if (nug_init() < 0)
		return 1;
	font_h = nug_font_h(NUG_SYSTEM);
	/* a file to open -- a Unix path, or the ProFile's (ProFile:folder:name,
	 * drive 0: through the desktop's helper) -- or a new document */
	if (argc > 1 && argv[1][0] != '/' && strchr(argv[1], ':'))
		nugedit_open(0, argv[1]);
	else
		nugedit_open(-1, argc > 1 ? argv[1] : NULL);
	while (nwins && (flush_redraws(), (r = nug_event(&e, busy() ? 80 : -1))) >= 0) {
		struct win *w, *m;

		if (r == 0) {
			tick_all();
			continue;
		}
		w = by_id(e.win);
		m = modal_w();
		switch (e.type) {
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
