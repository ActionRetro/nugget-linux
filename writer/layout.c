/*
 * The layout: each paragraph broken into lines to fit between its
 * indents (at spaces, after hyphens, or anywhere in a word longer than a
 * line), then every line placed on the pages, one after the other, a
 * page ending where the next line doesn't fit. Points are pixels (the
 * fonts are 75 dpi's, taken as 72), so the page on the screen is the page
 * on paper. Pages are stacked in the document's rows, PAGE_GAP apart.
 *
 * A paragraph changed is broken again alone; the pages are placed again
 * from it on (positions only: cheap).
 */
#include "nw.h"

void lay_mark(struct doc *d, int p)
{
	if (p < 0)
		p = 0;
	if (p < d->laid_from)
		d->laid_from = p;
}

int page_top(struct doc *d, int pg)
{
	return PAGE_GAP + pg * (d->ph + PAGE_GAP);
}

/* the indents in use: a list's default ones if it has none */
static void indents(struct para *p, int *li, int *fi)
{
	*li = p->a.li;
	*fi = p->a.fi;
	if (p->a.list) {
		if (*li <= 0)
			*li = 36 * (p->a.level + 1);
		if (*fi >= 0)
			*fi = 0;	/* (the label hangs in front of the text) */
	}
}

int list_label(struct doc *d, int i, u8 *out)
{
	struct para *p = d->p[i];
	int n = p->num, l = 0;

	(void)d;
	if (p->a.list == LI_BULLET) {
		out[0] = p->a.level % 3 == 1 ? 'o' : p->a.level % 3 == 2 ? 0x96 : 0x95;
		return 1;
	}
	if (p->a.list != LI_NUMBER)
		return 0;
	if (p->a.level % 3 == 1) {		/* a. b. ... z. aa. */
		int k = (n - 1) % 26;

		if (n > 26)
			out[l++] = 'a' + k;
		out[l++] = 'a' + k;
	} else if (p->a.level % 3 == 2) {	/* i. ii. ... */
		static const char *const r[] = { "", "i", "ii", "iii", "iv", "v", "vi", "vii",
			"viii", "ix", "x" };
		const char *s = n <= 10 ? r[n] : "x";

		while (*s)
			out[l++] = *s++;
	} else {
		char t[6];
		int k = 0;

		do
			t[k++] = '0' + n % 10;
		while ((n /= 10) && k < 5);
		while (k)
			out[l++] = t[--k];
	}
	out[l++] = '.';
	return l;
}

/* ---- walking a line's characters ---- */

static void lw_run(struct lwalk *w)
{
	int st = 0, i;

	for (i = 0; i < w->p->nr; i++) {
		if (w->i < st + w->p->r[i].len || i == w->p->nr - 1)
			break;
		st += w->p->r[i].len;
	}
	w->ri = i;
	w->rend = st + w->p->r[i].len;
	w->r = &w->p->r[i];
	w->f = face_for(w->d, w->r);
}

void lw_start(struct lwalk *w, struct doc *d, struct para *p, struct line *l)
{
	w->d = d, w->p = p, w->l = l;
	w->i = l->s;
	w->x = l->x * 16;
	w->extra = 0;
	if (p->a.align == AL_JUST && !l->last && l->nsp) {
		int li, fi, W;

		indents(p, &li, &fi);
		W = d->pw - d->ml - d->mr - li - p->a.ri - (l == p->ln ? fi : 0);
		if (W > l->w)
			w->extra = (W - l->w) * 16 / l->nsp;
	}
	lw_run(w);
}

static int tab_to(struct doc *d, struct para *p, int x)	/* x: from the margin */
{
	int i;

	for (i = 0; i < p->a.tabn; i++)
		if (p->a.tab[i] > x)
			return p->a.tab[i];
	return (x / TAB_DEFAULT + 1) * TAB_DEFAULT;
	(void)d;
}

int lw_adv(struct lwalk *w, int c)
{
	if (c == '\t') {
		int x = w->x / 16 - w->d->ml;

		return (tab_to(w->d, w->p, x) - x) * 16;
	}
	if (c == NW_LB || !w->f)
		return 0;
	if (c == NW_PGNUM || c == NW_PGCNT)
		return face_adv(w->f, '0') * 2 * 16;
	return face_adv(w->f, c) * 16 + (c == ' ' ? w->extra : 0);
}

void lw_step(struct lwalk *w)
{
	w->x += lw_adv(w, w->p->t[w->i]);
	w->i++;
	if (w->i >= w->rend && w->ri < w->p->nr - 1)
		lw_run(w);
}

/* ---- breaking a paragraph ---- */

static int add_line(struct para *p, struct line *l)
{
	if (p->nln == p->lcap) {
		int c = p->lcap ? p->lcap * 2 : 4;
		struct line *q = nw_realloc(p->ln, c * sizeof(*q));

		if (!q)
			return -1;
		p->ln = q;
		p->lcap = c;
	}
	p->ln[p->nln++] = *l;
	return 0;
}

static void finish_line(struct doc *d, struct para *p, struct line *l, int li, int fi, int first)
{
	int W = d->pw - d->ml - d->mr - li - p->a.ri - (first ? fi : 0);
	int x = d->ml + li + (first ? fi : 0);
	int h;

	if (!l->asc && !l->desc) {
		const struct face *f = face_for(d, run_at(p, l->s));

		l->asc = f ? f->asc : 10;
		l->desc = f ? f->desc : 3;
	}
	if (p->a.align == AL_CENTER)
		x += (W - (int)l->w) / 2;
	else if (p->a.align == AL_RIGHT)
		x += W - l->w;
	l->x = x;
	h = (l->asc + l->desc) * (p->a.ls ? p->a.ls : 100) / 100;
	if (h < l->asc + l->desc)
		h = l->asc + l->desc;		/* (spacing under single: not cut) */
	l->h = h;
}

int lay_para(struct doc *d, int pi)
{
	struct para *p = d->p[pi];
	struct line l;
	struct lwalk w;
	int li, fi, W, i, x, brk, brkw, brknsp, nsp, ri, rend;
	const struct face *f;

	indents(p, &li, &fi);
	p->nln = 0;
	memset(&l, 0, sizeof(l));
	w.d = d, w.p = p, w.extra = 0;
	i = 0;
	do {
		int first = !p->nln;

		W = d->pw - d->ml - d->mr - li - p->a.ri - (first ? fi : 0);
		if (W < 36)
			W = 36;
		l.s = i;
		l.asc = l.desc = 0;
		l.last = 0;
		x = (d->ml + li + (first ? fi : 0)) * 16;
		brk = -1, brkw = 0, brknsp = 0, nsp = 0;
		w.i = i;
		w.x = x;
		lw_run(&w);
		ri = w.ri, rend = w.rend, f = w.f;
		(void)ri;
		for (; i < p->n; ) {
			int c = p->t[i], a;

			if (i >= rend) {
				w.i = i;
				lw_run(&w);
				rend = w.rend, f = w.f;
			}
			w.x = x;
			a = lw_adv(&w, c);
			if (c == NW_LB) {
				i++;
				break;
			}
			if (c != ' ' && f) {		/* (spaces: no height alone) */
				int asc = f->asc, desc = f->desc;

				if (w.r->flags & RF_SUP)
					asc += f->asc / 2;
				if (w.r->flags & RF_SUB)
					desc += f->asc / 3;
				if (asc > l.asc)
					l.asc = asc;
				if (desc > l.desc)
					l.desc = desc;
			}
			if (c == ' ') {
				/* a break after it (trailing spaces hang over) */
				x += a;
				i++;
				while (i < p->n && p->t[i] == ' ') {
					w.x = x;
					x += lw_adv(&w, ' ');
					i++;
				}
				brk = i;
				brkw = x;
				brknsp = ++nsp;
				continue;
			}
			if (x + a - (d->ml + li + (first ? fi : 0)) * 16 > W * 16 && i > l.s) {
				/* past the edge: back to the last break, or here */
				if (brk > l.s) {
					i = brk;
					x = brkw;
					nsp = brknsp;
				}
				goto ended;
			}
			x += a;
			i++;
			if (c == '-' && i < p->n && p->t[i] != ' ') {
				brk = i;
				brkw = x;
				brknsp = nsp;
			}
		}
		l.last = i >= p->n;
ended:
		l.e = i;
		/* the width, less the spaces at the end */
		{
			int e = l.e, sp = 0;

			while (e > l.s && p->t[e - 1] == ' ') {
				e--;
				sp++;
			}
			if (e > l.s && p->t[e - 1] == NW_LB)
				e--;
			/* (x less the trailing spaces' advance: walked again) */
			{
				struct lwalk v = w;
				struct line tl = l;
				int k;

				tl.x = 0;
				v.l = &tl;
				v.i = l.s;
				v.x = (d->ml + li + (first ? fi : 0)) * 16;
				v.extra = 0;
				lw_run(&v);
				for (k = l.s; k < e; k++)
					lw_step(&v);
				l.w = (v.x - (d->ml + li + (first ? fi : 0)) * 16 + 15) / 16;
			}
			l.nsp = 0;
			{
				int k;

				for (k = l.s; k < e; k++)
					l.nsp += p->t[k] == ' ';
			}
			if (l.e > l.s && p->t[l.e - 1] == NW_LB)
				l.last = 1;	/* (justified no further) */
			(void)sp;
		}
		finish_line(d, p, &l, li, fi, first);
		if (add_line(p, &l))
			return -1;
	} while (i < p->n);
	if (p->n && p->t[p->n - 1] == NW_LB) {	/* (a line after the last break) */
		struct line e = p->ln[p->nln - 1];

		e.s = e.e = p->n;
		e.w = 0;
		e.nsp = 0;
		finish_line(d, p, &e, li, fi, 0);
		if (add_line(p, &e))
			return -1;
	}
	p->ln[p->nln - 1].last = 1;
	p->laid = 1;
	return 0;
}

/* ---- placing them on the pages ---- */

static int bottom_of(struct doc *d, int pg)
{
	return page_top(d, pg) + d->ph - d->mb;
}

static int text_top(struct doc *d, int pg)
{
	return page_top(d, pg) + d->mt;
}

int line_page(struct doc *d, int y)
{
	int pg = (y - PAGE_GAP) / (d->ph + PAGE_GAP);

	return pg < 0 ? 0 : pg;
}

void lay_doc(struct doc *d)
{
	int i, y, pg, start = d->laid_from;
	int num[9];

	for (i = 0; i < d->np; i++)
		if (!d->p[i]->laid && lay_para(d, i) == 0 && i < start)
			start = i;
	if (start >= d->np && d->npages)
		return;
	if (start > d->np - 1)
		start = d->np - 1;
	/* (from the paragraph before start's end: its line's page) */
	while (start > 0 && !d->p[start - 1]->nln)
		start--;
	if (start == 0) {
		pg = 0;
		y = text_top(d, 0);
	} else {
		struct para *q = d->p[start - 1];
		struct line *l = &q->ln[q->nln - 1];

		y = l->y + l->h + q->a.sa;
		pg = line_page(d, l->y);
	}
	/* list numbers: from the start, cheap */
	memset(num, 0, sizeof(num));
	for (i = 0; i < d->np; i++) {
		struct para *p = d->p[i];
		int lv = p->a.level < 9 ? p->a.level : 8, k;

		if (p->a.list == LI_NUMBER) {
			num[lv]++;
			for (k = lv + 1; k < 9; k++)
				num[k] = 0;
			p->num = num[lv] > 255 ? 255 : num[lv];
		} else if (p->a.list == LI_BULLET) {
			for (k = lv + 1; k < 9; k++)
				num[k] = 0;
		} else if (p->n)
			memset(num, 0, sizeof(num));
	}
	for (i = start; i < d->np; i++) {
		struct para *p = d->p[i];
		int k, top = y == text_top(d, pg);

		if (!p->nln)
			continue;
		if ((p->a.flags & PF_PAGEBRK) && i && !top) {
			pg++;
			y = text_top(d, pg);
			top = 1;
		}
		if (!top)
			y += p->a.sb;
		/* (a heading kept with the next paragraph's first line) */
		if ((p->a.flags & PF_KEEPNEXT) && !top && i + 1 < d->np && d->p[i + 1]->nln) {
			int need = p->a.sa + d->p[i + 1]->ln[0].h + d->p[i + 1]->a.sb;

			for (k = 0; k < p->nln; k++)
				need += p->ln[k].h;
			if (y + need > bottom_of(d, pg) && need < d->ph - d->mt - d->mb) {
				pg++;
				y = text_top(d, pg);
			}
		}
		for (k = 0; k < p->nln; k++) {
			struct line *l = &p->ln[k];

			if (y + l->h > bottom_of(d, pg) && y > text_top(d, pg)) {
				pg++;
				y = text_top(d, pg);
			}
			l->y = y;
			y += l->h;
		}
		y += p->a.sa;
	}
	d->npages = pg + 1;
	d->laid_from = d->np;
}

int doc_height(struct doc *d)
{
	return page_top(d, d->npages);
}

/* ---- finding things ---- */

int line_of(struct para *p, int o)
{
	int l;

	for (l = 0; l < p->nln - 1; l++)
		if (o < p->ln[l].e)
			break;
	return l;
}

int line_x_of(struct doc *d, struct para *p, int l, int o)
{
	struct lwalk w;

	lw_start(&w, d, p, &p->ln[l]);
	while (w.i < o && w.i < p->ln[l].e)
		lw_step(&w);
	return w.x / 16;
}

int line_o_at(struct doc *d, struct para *p, int l, int x)
{
	struct lwalk w;
	struct line *ln = &p->ln[l];
	/* (a line that wraps: its end is the next one's start) */
	int e = l < p->nln - 1 && ln->e > ln->s ? ln->e - 1 : ln->e;

	lw_start(&w, d, p, ln);
	x *= 16;
	while (w.i < e) {
		int a = lw_adv(&w, p->t[w.i]);

		if (w.x + a / 2 > x)
			break;
		lw_step(&w);
	}
	return w.i;
}

int para_at_y(struct doc *d, int y)
{
	int lo = 0, hi = d->np - 1;

	while (lo < hi) {
		int mid = (lo + hi + 1) / 2;

		if (d->p[mid]->nln && d->p[mid]->ln[0].y <= y)
			lo = mid;
		else
			hi = mid - 1;
	}
	return lo;
}

struct pos pos_at(struct doc *d, int x, int y)
{
	struct pos r;
	struct para *p;
	int l;

	r.p = para_at_y(d, y);
	p = d->p[r.p];
	for (l = 0; l < p->nln - 1; l++)
		if (y < p->ln[l].y + p->ln[l].h)
			break;
	/* (past the paragraph's last line, into the next's space before) */
	r.o = line_o_at(d, p, l, x);
	return r;
}
