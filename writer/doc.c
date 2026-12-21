/*
 * The document: paragraphs, each its text (a byte a character) and runs
 * of characters that look alike (font, size, bold and the rest), covering
 * it exactly -- an empty paragraph has one run of none, what typing there
 * gets. And the edits: text put in and taken out, paragraphs split and
 * joined, the looks of a stretch changed, copies of a stretch (the
 * clipboard's and undo's) made and put back.
 */
#include "nw.h"

const char *const st_name[ST_N] = {
	"Normal", "Title", "Subtitle", "Heading 1", "Heading 2", "Heading 3", "Quote", "Code",
};

struct para *para_new(void)
{
	struct para *p = nw_zalloc(sizeof(*p));

	if (!p)
		return NULL;
	p->r = nw_zalloc(sizeof(struct run) * 2);
	if (!p->r) {
		nw_free(p);
		return NULL;
	}
	p->rcap = 2;
	p->nr = 1;
	p->r[0].size = 24;
	p->a.ls = 100;
	return p;
}

void para_free(struct para *p)
{
	if (!p)
		return;
	nw_free(p->t);
	nw_free(p->r);
	nw_free(p->ln);
	nw_free(p);
}

struct doc *doc_new(void)
{
	struct doc *d = nw_zalloc(sizeof(*d));

	if (!d)
		return NULL;
	d->pw = 612, d->ph = 792;		/* US Letter, 1" margins */
	d->ml = d->mr = d->mt = d->mb = 72;
	d->ncolor = 1;
	d->nf = 0;
	return d;
}

void doc_free(struct doc *d)
{
	int i;

	if (!d)
		return;
	for (i = 0; i < d->np; i++)
		para_free(d->p[i]);
	nw_free(d->p);
	para_free(d->hdr);
	para_free(d->ftr);
	nw_free(d);
}

int doc_insert_para(struct doc *d, int at, struct para *p)
{
	if (d->np == d->pcap) {
		int c = d->pcap ? d->pcap * 2 : 32;
		struct para **q = nw_realloc(d->p, c * sizeof(*q));

		if (!q)
			return -1;
		d->p = q;
		d->pcap = c;
	}
	memmove(d->p + at + 1, d->p + at, (d->np - at) * sizeof(*d->p));
	d->p[at] = p;
	d->np++;
	lay_mark(d, at);
	return 0;
}

void doc_remove_para(struct doc *d, int at)
{
	para_free(d->p[at]);
	memmove(d->p + at, d->p + at + 1, (d->np - at - 1) * sizeof(*d->p));
	d->np--;
	lay_mark(d, at < d->np ? at : d->np - 1);
}

int doc_font(struct doc *d, const char *name, int n)
{
	int i;

	if (n < 0)
		n = strlen(name);
	if (n > 31)
		n = 31;
	for (i = 0; i < d->nf; i++)
		if ((int)strlen(d->fname[i]) == n && !nw_strncasecmp(d->fname[i], name, n))
			return i;
	if (d->nf == NW_NFONT)
		return 0;
	memcpy(d->fname[d->nf], name, n);
	d->fname[d->nf][n] = 0;
	d->ffam[d->nf] = 0;
	return d->nf++;
}

int doc_color(struct doc *d, u32 rgb)
{
	int i;

	if (!rgb)
		return 0;		/* (black: automatic) */
	for (i = 1; i < d->ncolor; i++)
		if (d->color[i] == rgb)
			return i;
	if (d->ncolor == NW_NCOLOR)
		return 0;
	d->color[d->ncolor] = rgb;
	return d->ncolor++;
}

static int same_look(const struct run *a, const struct run *b)
{
	return a->font == b->font && a->size == b->size && a->flags == b->flags && a->color == b->color;
}

static int text_room(struct para *p, int n)
{
	if (p->n + n > p->cap) {
		int c = p->cap + p->cap / 2 + 16;
		u8 *t;

		if (c < p->n + n)
			c = p->n + n + 16;
		if (c > 65000)
			return -1;		/* (a paragraph of 64 KB at most) */
		t = nw_realloc(p->t, c);
		if (!t)
			return -1;
		p->t = t;
		p->cap = c;
	}
	return 0;
}

static int run_room(struct para *p, int n)
{
	if (p->nr + n > p->rcap) {
		int c = p->rcap * 2 + n;
		struct run *r = nw_realloc(p->r, c * sizeof(*r));

		if (!r)
			return -1;
		p->r = r;
		p->rcap = c;
	}
	return 0;
}

/* the index of the run that starts at o, split there if need be (nr: at
 * the end); -1, no memory */
static int split_at(struct para *p, int o)
{
	int i, s = 0;

	for (i = 0; i < p->nr; i++) {
		if (o == s)
			return i;
		if (o < s + p->r[i].len) {
			if (run_room(p, 1))
				return -1;
			memmove(p->r + i + 1, p->r + i, (p->nr - i) * sizeof(*p->r));
			p->nr++;
			p->r[i].len = o - s;
			p->r[i + 1].len -= o - s;
			return i + 1;
		}
		s += p->r[i].len;
	}
	return p->nr;
}

void para_merge_runs(struct para *p)
{
	int i, j;

	/* empty runs out (one kept, if all are), alike neighbors joined */
	for (i = j = 0; i < p->nr; i++) {
		if (!p->r[i].len && (p->n || j))
			continue;
		if (j && same_look(&p->r[j - 1], &p->r[i]))
			p->r[j - 1].len += p->r[i].len;
		else
			p->r[j++] = p->r[i];
	}
	if (!j) {
		p->r[0].len = 0;
		j = 1;
	}
	p->nr = j;
}

int para_runs_ok(struct para *p)
{
	int i, s = 0;

	for (i = 0; i < p->nr; i++)
		s += p->r[i].len;
	return s == p->n && p->nr > 0;
}

struct run *run_at(struct para *p, int o)
{
	int i, s = 0;

	if (o <= 0)
		return &p->r[0];
	for (i = 0; i < p->nr; i++) {
		s += p->r[i].len;
		if (o <= s)
			return &p->r[i];
	}
	return &p->r[p->nr - 1];
}

/* n characters at o, looking like as */
static int para_ins(struct para *p, int o, const u8 *s, int n, const struct run *as)
{
	int i;

	if (!n)
		return 0;
	if (text_room(p, n))
		return -1;
	memmove(p->t + o + n, p->t + o, p->n - o);
	memcpy(p->t + o, s, n);
	p->n += n;
	/* the run typing at o continues (o's left, or an empty one at o)
	 * taking them, if it looks so */
	{
		int st = 0;

		for (i = 0; i < p->nr; i++) {
			int e = st + p->r[i].len;

			if ((o > st && o <= e) || (o == st && (!o || !p->r[i].len))) {
				if (same_look(&p->r[i], as)) {
					p->r[i].len += n;
					return 0;
				}
				break;
			}
			st = e;
		}
	}
	p->n -= n;			/* (as it was, to split the runs) */
	i = split_at(p, o);
	p->n += n;
	if (i < 0 || run_room(p, 1))
		return -1;
	memmove(p->r + i + 1, p->r + i, (p->nr - i) * sizeof(*p->r));
	p->nr++;
	p->r[i] = *as;
	p->r[i].len = n;
	para_merge_runs(p);
	return 0;
}

int para_append(struct para *p, const u8 *s, int n, const struct run *r)
{
	return para_ins(p, p->n, s, n, r);
}

/* characters s..e out */
static void para_del(struct para *p, int s, int e)
{
	int i, st = 0;

	if (e <= s)
		return;
	memmove(p->t + s, p->t + e, p->n - e);
	p->n -= e - s;
	for (i = 0; i < p->nr; i++) {
		int rs = st, re = st + p->r[i].len;
		int a = rs > s ? rs : s, b = re < e ? re : e;

		if (b > a)
			p->r[i].len -= b - a;
		st = re;
	}
	para_merge_runs(p);
}

/* src's characters from o on, appended to dst */
static int para_join(struct para *dst, struct para *src, int o)
{
	int i, st = 0;

	if (text_room(dst, src->n - o) || run_room(dst, src->nr))
		return -1;
	if (!dst->n)
		dst->nr = 0;		/* (its empty run: src's looks instead) */
	for (i = 0; i < src->nr; i++) {
		int rs = st, re = st + src->r[i].len, a = rs > o ? rs : o;

		st = re;
		if (re > a || (!src->n && !dst->n)) {
			dst->r[dst->nr] = src->r[i];
			dst->r[dst->nr].len = re - a;
			dst->nr++;
		}
	}
	if (!dst->nr) {			/* (nothing came: the empty run back) */
		dst->r[0] = src->r[src->nr - 1];
		dst->r[0].len = 0;
		dst->nr = 1;
	}
	memcpy(dst->t + dst->n, src->t + o, src->n - o);
	dst->n += src->n - o;
	para_merge_runs(dst);
	return 0;
}

void para_touch(struct doc *d, int p)
{
	d->p[p]->laid = 0;
	lay_mark(d, p);
	d->dirty = 1;
}

int pos_cmp(struct pos a, struct pos b)
{
	return a.p != b.p ? a.p - b.p : a.o - b.o;
}

int doc_insert(struct doc *d, struct pos at, const u8 *s, int n, const struct run *as)
{
	struct para *p = d->p[at.p];
	struct run r = as ? *as : *run_at(p, at.o);

	if (para_ins(p, at.o, s, n, &r))
		return -1;
	para_touch(d, at.p);
	return 0;
}

int doc_delete(struct doc *d, struct pos a, struct pos b)
{
	int i;

	if (pos_cmp(a, b) >= 0)
		return 0;
	if (a.p == b.p) {
		para_del(d->p[a.p], a.o, b.o);
		para_touch(d, a.p);
		return 0;
	}
	para_del(d->p[a.p], a.o, d->p[a.p]->n);
	if (para_join(d->p[a.p], d->p[b.p], b.o))
		return -1;
	if (!a.o)			/* (all of the first went: the last's looks) */
		d->p[a.p]->a = d->p[b.p]->a;
	for (i = b.p; i > a.p; i--)
		doc_remove_para(d, i);
	para_touch(d, a.p);
	return 0;
}

int doc_split(struct doc *d, struct pos at)
{
	struct para *p = d->p[at.p], *q = para_new();
	struct run r = *run_at(p, at.o);

	if (!q)
		return -1;
	q->a = p->a;
	q->a.flags &= ~PF_PAGEBRK;
	if (at.o == p->n && p->a.style != ST_NORMAL && p->a.style != ST_QUOTE &&
	    p->a.style != ST_CODE) {	/* (after a heading: Normal) */
		q->a.style = ST_NORMAL;
		style_pattr(ST_NORMAL, &q->a);
		q->a.list = p->a.list, q->a.level = p->a.level;
		style_run(ST_NORMAL, &r, d);
	}
	q->r[0] = r;
	q->r[0].len = 0;
	if (at.o < p->n && para_join(q, p, at.o)) {
		para_free(q);
		return -1;
	}
	if (doc_insert_para(d, at.p + 1, q)) {
		para_free(q);
		return -1;
	}
	if (at.o < p->n)
		para_del(p, at.o, p->n);
	if (!at.o && p->n == 0) {	/* (at the start: the empty one keeps its looks) */
		p->r[0] = r;
		p->r[0].len = 0;
	}
	para_touch(d, at.p);
	para_touch(d, at.p + 1);
	return 0;
}

int doc_set_char(struct doc *d, struct pos a, struct pos b, int what, int mask, int val)
{
	int pi;

	for (pi = a.p; pi <= b.p; pi++) {
		struct para *p = d->p[pi];
		int s = pi == a.p ? a.o : 0, e = pi == b.p ? b.o : p->n, i, j;

		if (e <= s && p->n)
			continue;
		if (!p->n)
			i = 0, j = 1;
		else {
			i = split_at(p, s);
			j = split_at(p, e);
			if (i < 0 || j < 0)
				return -1;
		}
		for (; i < j; i++) {
			struct run *r = &p->r[i];

			switch (what) {
			case CA_FLAGS:
				r->flags = (r->flags & ~mask) | (val & mask);
				if (val & mask & RF_SUP)
					r->flags &= ~RF_SUB;
				if (val & mask & RF_SUB)
					r->flags &= ~RF_SUP;
				break;
			case CA_FONT: r->font = val; break;
			case CA_SIZE: r->size = val; break;
			case CA_COLOR: r->color = val; break;
			}
		}
		para_merge_runs(p);
		para_touch(d, pi);
	}
	return 0;
}

/* the styles' looks: Normal's font the document's first (its body
 * font), the headings' a sans serif's */
void style_run(int style, struct run *r, struct doc *d)
{
	int sans = doc_font(d, "Arial", -1);

	r->flags = 0;
	r->color = 0;
	r->font = 0;
	r->size = 24;
	switch (style) {
	case ST_TITLE: r->font = sans, r->size = 56, r->flags = RF_B; break;
	case ST_SUBTITLE: r->font = sans, r->size = 36; break;
	case ST_H1: r->font = sans, r->size = 36, r->flags = RF_B; break;
	case ST_H2: r->font = sans, r->size = 28, r->flags = RF_B; break;
	case ST_H3: r->font = sans, r->size = 24, r->flags = RF_B; break;
	case ST_QUOTE: r->flags = RF_I; break;
	case ST_CODE: r->font = doc_font(d, "Courier New", -1), r->size = 20; break;
	}
}

void style_pattr(int style, struct pattr *a)
{
	a->style = style;
	a->align = AL_LEFT;
	a->li = a->ri = a->fi = 0;
	a->sb = 0, a->sa = 8;
	a->ls = 115;
	switch (style) {
	case ST_TITLE: a->align = AL_CENTER, a->sb = 0, a->sa = 12; break;
	case ST_SUBTITLE: a->align = AL_CENTER, a->sa = 12; break;
	case ST_H1: a->sb = 18, a->sa = 8, a->flags |= PF_KEEPNEXT; break;
	case ST_H2: a->sb = 12, a->sa = 6, a->flags |= PF_KEEPNEXT; break;
	case ST_H3: a->sb = 10, a->sa = 4, a->flags |= PF_KEEPNEXT; break;
	case ST_QUOTE: a->li = a->ri = 36; break;
	case ST_CODE: a->sa = 0, a->ls = 100; break;
	}
	if (style < ST_H1 || style > ST_H3)
		a->flags &= ~PF_KEEPNEXT;
}

void doc_set_style(struct doc *d, int pi, int style)
{
	struct para *p = d->p[pi];
	struct run r;
	int i, list = p->a.list, level = p->a.level, fl = p->a.flags & PF_PAGEBRK;

	style_pattr(style, &p->a);
	p->a.list = list, p->a.level = level;
	p->a.flags |= fl;
	if (!d->nf)
		doc_font(d, "Times New Roman", -1);
	style_run(style, &r, d);
	for (i = 0; i < p->nr; i++) {		/* (underlines and colors kept) */
		r.len = p->r[i].len;
		r.flags = (r.flags & ~(RF_U | RF_S | RF_SUP | RF_SUB)) |
			  (p->r[i].flags & (RF_U | RF_S | RF_SUP | RF_SUB));
		if (style == ST_NORMAL || style == ST_QUOTE)
			r.flags |= p->r[i].flags & (RF_B | RF_I);
		r.color = p->r[i].color;
		p->r[i] = r;
	}
	para_merge_runs(p);
	para_touch(d, pi);
}

/* ---- copies of a stretch ---- */

static struct para *para_copy(struct para *s, int from, int to)
{
	struct para *q = para_new();
	struct para tmp;

	if (!q)
		return NULL;
	q->a = s->a;
	q->r[0] = *run_at(s, from);
	q->r[0].len = 0;
	if (to < s->n) {		/* (s cut at to, for para_join) */
		tmp = *s;
		tmp.n = to;
		tmp.r = nw_alloc(s->nr * sizeof(struct run));
		if (!tmp.r) {
			para_free(q);
			return NULL;
		}
		memcpy(tmp.r, s->r, s->nr * sizeof(struct run));
		{
			int i, st = 0;

			for (i = 0; i < tmp.nr; i++) {
				if (st + tmp.r[i].len > to)
					tmp.r[i].len = to > st ? to - st : 0;
				st += s->r[i].len;
			}
		}
		if (para_join(q, &tmp, from)) {
			nw_free(tmp.r);
			para_free(q);
			return NULL;
		}
		nw_free(tmp.r);
	} else if (from < s->n && para_join(q, s, from)) {
		para_free(q);
		return NULL;
	}
	return q;
}

struct doc *doc_copy(struct doc *d, struct pos a, struct pos b)
{
	struct doc *c = doc_new();
	int i;

	if (!c)
		return NULL;
	memcpy(c->fname, d->fname, sizeof(d->fname));
	memcpy(c->ffam, d->ffam, sizeof(d->ffam));
	c->nf = d->nf;
	memcpy(c->color, d->color, sizeof(d->color));
	c->ncolor = d->ncolor;
	c->pw = d->pw, c->ph = d->ph, c->ml = d->ml, c->mr = d->mr, c->mt = d->mt, c->mb = d->mb;
	for (i = a.p; i <= b.p; i++) {
		struct para *q = para_copy(d->p[i], i == a.p ? a.o : 0, i == b.p ? b.o : d->p[i]->n);

		if (!q || doc_insert_para(c, c->np, q)) {
			para_free(q);
			doc_free(c);
			return NULL;
		}
	}
	return c;
}

/* c's fonts and colors as d's numbers */
static void remap(struct doc *d, struct doc *c, struct para *p)
{
	int i;

	for (i = 0; i < p->nr; i++) {
		struct run *r = &p->r[i];

		r->font = r->font < c->nf ? doc_font(d, c->fname[r->font], -1) : 0;
		r->color = r->color && r->color < c->ncolor ? doc_color(d, c->color[r->color]) : 0;
	}
}

int doc_paste(struct doc *d, struct pos at, struct doc *c, struct pos *end)
{
	int i;

	for (i = 0; i < c->np; i++)
		remap(d, c, c->p[i]);
	if (c->np == 1) {
		struct para *s = c->p[0], *p = d->p[at.p];
		int k, st = at.o;

		for (k = 0; k < s->nr; k++) {
			if (s->r[k].len && para_ins(p, st, s->t + (st - at.o), s->r[k].len, &s->r[k]))
				return -1;
			st += s->r[k].len;
		}
		para_touch(d, at.p);
		end->p = at.p, end->o = st;
		return 0;
	}
	/* several: split, the first's text onto the first part, the middle
	 * ones in whole, the last's before the second part */
	if (doc_split(d, at))
		return -1;
	{
		struct para *first = d->p[at.p], *s = c->p[0];

		if (para_join(first, s, 0))
			return -1;
		if (!at.o)
			first->a = s->a;
		para_touch(d, at.p);
	}
	for (i = 1; i < c->np - 1; i++) {
		struct para *q = para_copy(c->p[i], 0, c->p[i]->n);

		if (!q || doc_insert_para(d, at.p + i, q)) {
			para_free(q);
			return -1;
		}
	}
	{
		struct para *last = c->p[c->np - 1], *q = para_copy(last, 0, last->n);
		int li = at.p + c->np - 1;
		struct para *tail = d->p[li];

		if (!q)
			return -1;
		if (para_join(q, tail, 0)) {
			para_free(q);
			return -1;
		}
		q->a = tail->n ? tail->a : last->a;
		para_free(d->p[li]);
		d->p[li] = q;
		para_touch(d, li);
		end->p = li, end->o = last->n;
	}
	return 0;
}

/* ---- the importers' ---- */

struct para *imp_para(struct doc *d)
{
	struct para *p = para_new();

	if (!p)
		return NULL;
	if (d->np && d->p[d->np - 1]->nr)	/* (the last's looks, to start) */
		p->r[0] = d->p[d->np - 1]->r[d->p[d->np - 1]->nr - 1], p->r[0].len = 0;
	if (doc_insert_para(d, d->np, p)) {
		para_free(p);
		return NULL;
	}
	return p;
}

void imp_finish(struct doc *d)
{
	int i;

	if (!d->nf)
		doc_font(d, "Times New Roman", -1);
	if (!d->np)
		imp_para(d);
	for (i = 0; i < d->np; i++) {
		para_merge_runs(d->p[i]);
		if (!para_runs_ok(d->p[i])) {	/* (an importer's slip: one run) */
			d->p[i]->nr = 1;
			d->p[i]->r[0].len = d->p[i]->n;
		}
		d->p[i]->laid = 0;
	}
	d->laid_from = 0;
	d->dirty = 0;
}
