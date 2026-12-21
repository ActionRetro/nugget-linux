/*
 * OpenDocument Text (.odt, LibreOffice's own), read and written.
 *
 * Read: content.xml's text:p, text:h and text:list, their looks from the
 * automatic styles there and the named ones in styles.xml (what each is
 * based on first); spans; text:s, text:tab, text:line-break; page
 * numbers and counts; the page's size and margins and the header and
 * footer (styles.xml's first master page). Tables' rows as paragraphs,
 * cells apart at tabs. Frames, notes and annotations left out.
 *
 * Written: a style of its own for each different paragraph's and run's
 * looks (P1..., T1...) based on NugWrite's named ones, lists as lists.
 */
#include "nw.h"

#define UNSET (-32768)

struct oprops {
	s16 font, size, color;		/* (size: half points; or -percent) */
	u8 fset, fval;
	s16 align, li, ri, fi, sb, sa, ls;
	u8 pset, pval;
};
struct osty {
	char name[40], parent[40];
	u8 family;			/* 1 paragraph, 2 text */
	u8 st;
	struct oprops p;
	char list[24];			/* (a paragraph style's list style) */
};
struct olist { char name[24]; u16 bullet; };	/* (levels that are bullets) */

#define NOSTY 160
#define NOLIST 16
#define NFFACE 24
struct ox {
	struct doc *d;
	struct osty *sty;
	int nsty;
	struct olist lists[NOLIST];
	int nlists;
	struct { char name[32]; s16 font; } ff[NFFACE];
	int nff;
	struct oprops def;
	char master_layout[40];
	/* reading the body */
	int lvl;			/* list depth (-1 none) */
	u16 lbullet;			/* the list's bullet levels */
	int tdepth, tcell, ncol;
	struct para *row;
	int sp;				/* (the last character a space: collapsing) */
};

static void op_unset(struct oprops *p)
{
	p->font = p->size = p->color = UNSET;
	p->align = p->li = p->ri = p->fi = p->sb = p->sa = p->ls = UNSET;
	p->fset = p->fval = p->pset = p->pval = 0;
}

static void op_over(struct oprops *a, const struct oprops *b)
{
	if (b->font != UNSET) a->font = b->font;
	if (b->size != UNSET) {
		if (b->size < 0 && a->size != UNSET && a->size > 0)
			a->size = a->size * -b->size / 100;
		else if (b->size > 0)
			a->size = b->size;
	}
	if (b->color != UNSET) a->color = b->color;
	a->fval = (a->fval & ~b->fset) | (b->fval & b->fset);
	a->fset |= b->fset;
	if (b->align != UNSET) a->align = b->align;
	if (b->li != UNSET) a->li = b->li;
	if (b->ri != UNSET) a->ri = b->ri;
	if (b->fi != UNSET) a->fi = b->fi;
	if (b->sb != UNSET) a->sb = b->sb;
	if (b->sa != UNSET) a->sa = b->sa;
	if (b->ls != UNSET) a->ls = b->ls;
	a->pval = (a->pval & ~b->pset) | (b->pval & b->pset);
	a->pset |= b->pset;
}

/* a length in points: "2.54cm", "1in", "12pt", "0.5inch", "10mm", "3pc" */
static int len_pt(const char *v, int n)
{
	int whole = 0, frac = 0, fd = 1, i = 0, neg = 0;
	long t;

	if (i < n && v[i] == '-')
		neg = 1, i++;
	for (; i < n && v[i] >= '0' && v[i] <= '9'; i++)
		whole = whole * 10 + v[i] - '0';
	if (i < n && v[i] == '.')
		for (i++; i < n && v[i] >= '0' && v[i] <= '9'; i++)
			if (fd < 10000)
				frac = frac * 10 + v[i] - '0', fd *= 10;
	t = (long)whole * 10000 + (long)frac * (10000 / fd);	/* (1/10000ths) */
	if (i + 1 < n && v[i] == 'c' && v[i + 1] == 'm')
		t = t * 72 / 254 / 100;
	else if (i + 1 < n && v[i] == 'm' && v[i + 1] == 'm')
		t = t * 72 / 254 / 1000;
	else if (i + 1 < n && v[i] == 'i' && v[i + 1] == 'n')
		t = t * 72 / 10000;
	else if (i + 1 < n && v[i] == 'p' && v[i + 1] == 'c')
		t = t * 12 / 10000;
	else if (i + 1 < n && v[i] == 'p' && v[i + 1] == 'x')
		t = t * 3 / 4 / 10000;
	else
		t = t / 10000;
	return neg ? -(int)t : (int)t;
}

static int is_val(const char *v, int n, const char *s)
{
	return v && n == (int)strlen(s) && !memcmp(v, s, n);
}

static int known_ostyle(const char *n, int l)
{
	static const struct { const char *n; int st; } k[] = {
		{ "Title", ST_TITLE }, { "Subtitle", ST_SUBTITLE },
		{ "Heading_20_1", ST_H1 }, { "Heading_20_2", ST_H2 }, { "Heading_20_3", ST_H3 },
		{ "Heading_20_4", ST_H3 }, { "Heading_20_5", ST_H3 }, { "Heading_20_6", ST_H3 },
		{ "Heading 1", ST_H1 }, { "Heading 2", ST_H2 }, { "Heading 3", ST_H3 },
		{ "Quotations", ST_QUOTE }, { "Quote", ST_QUOTE }, { "Block_20_Text", ST_QUOTE },
		{ "Preformatted_20_Text", ST_CODE }, { "Source_20_Text", ST_CODE }, { "Code", ST_CODE },
	};
	int i;

	for (i = 0; i < (int)(sizeof(k) / sizeof(k[0])); i++)
		if ((int)strlen(k[i].n) == l && !memcmp(n, k[i].n, l))
			return k[i].st;
	return 0;
}

static s16 font_named(struct ox *z, const char *v, int n)
{
	int i;

	for (i = 0; i < z->nff; i++)
		if ((int)strlen(z->ff[i].name) == n && !memcmp(z->ff[i].name, v, n))
			return z->ff[i].font;
	return doc_font(z->d, v, n);
}

static u32 rgb_of(const char *v, int n)
{
	u32 c = 0;
	int i;

	if (n != 7 || v[0] != '#')
		return 0;
	for (i = 1; i < 7; i++)
		c = c << 4 | (v[i] <= '9' ? v[i] - '0' : (v[i] | 32) - 'a' + 10);
	return c;
}

/* a style's properties elements' attributes */
static void read_props(struct ox *z, struct xml *x, struct oprops *p)
{
	const char *v;
	int n;

	if (xml_is(x, "style:text-properties")) {
		if ((v = xml_attr(x, "style:font-name", &n)))
			p->font = font_named(z, v, n);
		else if ((v = xml_attr(x, "fo:font-family", &n))) {
			if (n > 1 && (v[0] == '\'' || v[0] == '"'))
				v++, n -= 2;
			p->font = doc_font(z->d, v, n);
		}
		if ((v = xml_attr(x, "fo:font-size", &n))) {
			if (n && v[n - 1] == '%')
				p->size = -nw_atoi(v, n);
			else {
				/* (half points: "11.5pt" too) */
				int hp = len_pt(v, n) * 2;
				const char *dot = memchr(v, '.', n);

				if (dot && dot[1] >= '5' && dot[1] <= '9')
					hp++;
				p->size = hp;
			}
		}
		if ((v = xml_attr(x, "fo:font-weight", &n)))
			p->fset |= RF_B, p->fval = is_val(v, n, "bold") || (n == 3 && v[0] >= '6') ?
						   p->fval | RF_B : p->fval & ~RF_B;
		if ((v = xml_attr(x, "fo:font-style", &n)))
			p->fset |= RF_I, p->fval = is_val(v, n, "italic") || is_val(v, n, "oblique") ?
						   p->fval | RF_I : p->fval & ~RF_I;
		if ((v = xml_attr(x, "style:text-underline-style", &n)))
			p->fset |= RF_U, p->fval = is_val(v, n, "none") ? p->fval & ~RF_U : p->fval | RF_U;
		if ((v = xml_attr(x, "style:text-line-through-style", &n)))
			p->fset |= RF_S, p->fval = is_val(v, n, "none") ? p->fval & ~RF_S : p->fval | RF_S;
		if ((v = xml_attr(x, "style:text-position", &n))) {
			p->fset |= RF_SUP | RF_SUB;
			p->fval &= ~(RF_SUP | RF_SUB);
			if (n >= 5 && !memcmp(v, "super", 5))
				p->fval |= RF_SUP;
			else if (n >= 3 && !memcmp(v, "sub", 3))
				p->fval |= RF_SUB;
			else if (n && v[0] == '-')
				p->fval |= RF_SUB;
			else if (n && v[0] >= '1' && v[0] <= '9')
				p->fval |= RF_SUP;
		}
		if ((v = xml_attr(x, "fo:color", &n)))
			p->color = doc_color(z->d, rgb_of(v, n));
	} else if (xml_is(x, "style:paragraph-properties")) {
		if ((v = xml_attr(x, "fo:text-align", &n)))
			p->align = is_val(v, n, "center") ? AL_CENTER : is_val(v, n, "end") || is_val(v, n, "right") ?
				   AL_RIGHT : is_val(v, n, "justify") ? AL_JUST : AL_LEFT;
		if ((v = xml_attr(x, "fo:margin-left", &n)) || (v = xml_attr(x, "fo:margin-start", &n)))
			p->li = len_pt(v, n);
		if ((v = xml_attr(x, "fo:margin-right", &n)) || (v = xml_attr(x, "fo:margin-end", &n)))
			p->ri = len_pt(v, n);
		if ((v = xml_attr(x, "fo:text-indent", &n)))
			p->fi = len_pt(v, n);
		if ((v = xml_attr(x, "fo:margin-top", &n)))
			p->sb = len_pt(v, n);
		if ((v = xml_attr(x, "fo:margin-bottom", &n)))
			p->sa = len_pt(v, n);
		if ((v = xml_attr(x, "fo:line-height", &n)) && n && v[n - 1] == '%')
			p->ls = nw_atoi(v, n);
		if ((v = xml_attr(x, "fo:break-before", &n)))
			p->pset |= PF_PAGEBRK, p->pval = is_val(v, n, "page") ? p->pval | PF_PAGEBRK :
							     p->pval & ~PF_PAGEBRK;
		if ((v = xml_attr(x, "fo:keep-with-next", &n)))
			p->pset |= PF_KEEPNEXT, p->pval = is_val(v, n, "always") ? p->pval | PF_KEEPNEXT :
							       p->pval & ~PF_KEEPNEXT;
	}
}

static void read_styles_part(struct ox *z, const char *s, unsigned n, int is_styles)
{
	struct xml x;

	xml_init(&x, s, n);
	while (xml_next(&x) != X_EOF) {
		const char *v;
		int l;

		if (x.type != X_OPEN)
			continue;
		if (xml_is(&x, "office:body"))
			break;
		if (xml_is(&x, "style:font-face") && z->nff < NFFACE) {
			v = xml_attr(&x, "style:name", &l);
			if (v && l < 32) {
				const char *f;
				int fl;

				memcpy(z->ff[z->nff].name, v, l);
				z->ff[z->nff].name[l] = 0;
				f = xml_attr(&x, "svg:font-family", &fl);
				if (f && fl > 1 && (f[0] == '\'' || f[0] == '"'))
					f++, fl -= 2;
				else if (f && fl > 12 && !memcmp(f, "&apos;", 6))
					f += 6, fl -= 12;
				z->ff[z->nff].font = f ? doc_font(z->d, f, fl) : doc_font(z->d, v, l);
				z->nff++;
			}
		} else if (xml_is(&x, "style:default-style")) {
			int d = x.depth;

			v = xml_attr(&x, "style:family", &l);
			if (!is_val(v, l, "paragraph") || x.empty) {
				xml_skip(&x);
				continue;
			}
			while (xml_next(&x) != X_EOF && x.depth >= d)
				if (x.type == X_OPEN)
					read_props(z, &x, &z->def);
		} else if (xml_is(&x, "style:style") && z->nsty < NOSTY) {
			struct osty *t = &z->sty[z->nsty];
			int d = x.depth;

			memset(t, 0, sizeof(*t));
			op_unset(&t->p);
			v = xml_attr(&x, "style:name", &l);
			if (v && l < 40)
				memcpy(t->name, v, l);
			v = xml_attr(&x, "style:parent-style-name", &l);
			if (v && l < 40)
				memcpy(t->parent, v, l);
			v = xml_attr(&x, "style:family", &l);
			t->family = is_val(v, l, "paragraph") ? 1 : is_val(v, l, "text") ? 2 : 0;
			v = xml_attr(&x, "style:list-style-name", &l);
			if (v && l < 24)
				memcpy(t->list, v, l);
			t->st = known_ostyle(t->name, strlen(t->name));
			if ((v = xml_attr(&x, "style:display-name", &l)) && !t->st)
				t->st = known_ostyle(v, l);
			if ((v = xml_attr(&x, "style:default-outline-level", &l)) && !t->st && is_styles) {
				int lv = nw_atoi(v, l);

				t->st = lv == 1 ? ST_H1 : lv == 2 ? ST_H2 : lv >= 3 ? ST_H3 : 0;
			}
			if (!x.empty)
				while (xml_next(&x) != X_EOF && x.depth >= d)
					if (x.type == X_OPEN)
						read_props(z, &x, &t->p);
			if (t->family)
				z->nsty++;
		} else if (xml_is(&x, "text:list-style") && z->nlists < NOLIST) {
			struct olist *ls = &z->lists[z->nlists];
			int d = x.depth;

			memset(ls, 0, sizeof(*ls));
			v = xml_attr(&x, "style:name", &l);
			if (v && l < 24)
				memcpy(ls->name, v, l);
			if (!x.empty)
				while (xml_next(&x) != X_EOF && x.depth >= d)
					if (x.type == X_OPEN && xml_is(&x, "text:list-level-style-bullet")) {
						int lv = xml_attr_int(&x, "text:level", 1) - 1;

						if (lv >= 0 && lv < 16)
							ls->bullet |= 1 << lv;
					}
			z->nlists++;
		} else if (xml_is(&x, "style:page-layout-properties")) {
			/* (the first page layout: the master page's, mostly) */
			if (!z->master_layout[1]) {
				if ((v = xml_attr(&x, "fo:page-width", &l))) z->d->pw = len_pt(v, l);
				if ((v = xml_attr(&x, "fo:page-height", &l))) z->d->ph = len_pt(v, l);
				if ((v = xml_attr(&x, "fo:margin-top", &l))) z->d->mt = len_pt(v, l);
				if ((v = xml_attr(&x, "fo:margin-bottom", &l))) z->d->mb = len_pt(v, l);
				if ((v = xml_attr(&x, "fo:margin-left", &l))) z->d->ml = len_pt(v, l);
				if ((v = xml_attr(&x, "fo:margin-right", &l))) z->d->mr = len_pt(v, l);
				z->master_layout[1] = 1;
				if (z->d->pw < 144 || z->d->ph < 144)
					z->d->pw = 612, z->d->ph = 792;
			}
		}
	}
}

static struct osty *ostyle(struct ox *z, const char *name, int n, int family)
{
	int i;

	for (i = 0; i < z->nsty; i++)
		if (z->sty[i].family == family && (int)strlen(z->sty[i].name) == n &&
		    !memcmp(z->sty[i].name, name, n))
			return &z->sty[i];
	return NULL;
}

static void ostyle_apply(struct ox *z, struct osty *t, struct oprops *p, int *st, int depth)
{
	if (!t || depth > 8)
		return;
	if (t->parent[0])
		ostyle_apply(z, ostyle(z, t->parent, strlen(t->parent), t->family), p, st, depth + 1);
	op_over(p, &t->p);
	if (st && t->st)
		*st = t->st;
}

static struct olist *olist_of(struct ox *z, const char *name, int n)
{
	int i;

	for (i = 0; i < z->nlists; i++)
		if ((int)strlen(z->lists[i].name) == n && !memcmp(z->lists[i].name, name, n))
			return &z->lists[i];
	return NULL;
}

/* ---- the body ---- */

static void otext(struct ox *z, struct para *p, const u8 *s, int n, struct oprops *op)
{
	struct run r;

	memset(&r, 0, sizeof(r));
	r.font = op->font != UNSET ? op->font : 0;
	r.size = op->size != UNSET && op->size > 0 ? op->size : 24;
	r.flags = op->fval & op->fset;
	r.color = op->color != UNSET ? op->color : 0;
	para_append(p, s, n, &r);
	(void)z;
}

static void oput_raw(struct ox *z, struct para *p, const char *s, int n, struct oprops *op)
{
	u8 t[160];

	while (n > 0) {
		int k = n > 150 ? 150 : n, m, j, o = 0;

		while (k < n && (s[k] & 0xC0) == 0x80)
			k++;
		{
			int a = k;

			while (a > 0 && k - a < 10 && s[a - 1] != '&' && s[a - 1] != ';')
				a--;
			if (a > 0 && s[a - 1] == '&')
				while (k < n && s[k - 1] != ';')
					k++;
		}
		m = xml_decode(s, k, t, sizeof(t));
		/* (white space folded, as ODF says) */
		for (j = 0; j < m; j++) {
			int c = t[j];

			if (c == '\n' || c == '\r' || c == '\t')
				c = ' ';
			if (c == ' ') {
				if (z->sp)
					continue;
				z->sp = 1;
			} else
				z->sp = 0;
			t[o++] = c;
		}
		if (o)
			otext(z, p, t, o, op);
		s += k;
		n -= k;
	}
}

static void read_inline(struct ox *z, struct xml *x, struct para *p, struct oprops *base, int d)
{
	while (xml_next(x) != X_EOF && x->depth >= d) {
		if (x->type == X_TEXT) {
			oput_raw(z, p, x->text, x->tlen, base);
			continue;
		}
		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "text:span")) {
			struct oprops op = *base;
			int l;
			const char *v = xml_attr(x, "text:style-name", &l);

			if (v)
				ostyle_apply(z, ostyle(z, v, l, 2), &op, NULL, 0);
			if (!x->empty)
				read_inline(z, x, p, &op, x->depth);
			else
				xml_next(x);
		} else if (xml_is(x, "text:s")) {
			int c = xml_attr_int(x, "text:c", 1);
			u8 sp = ' ';

			while (c-- > 0 && c < 200)
				otext(z, p, &sp, 1, base);
			z->sp = 1;
			if (x->empty)
				xml_next(x);
		} else if (xml_is(x, "text:tab")) {
			u8 t = '\t';

			otext(z, p, &t, 1, base);
			z->sp = 0;
			if (x->empty)
				xml_next(x);
		} else if (xml_is(x, "text:line-break")) {
			u8 t = NW_LB;

			otext(z, p, &t, 1, base);
			z->sp = 1;
			if (x->empty)
				xml_next(x);
		} else if (xml_is(x, "text:page-number") || xml_is(x, "text:page-count")) {
			u8 t = x->name[10] == 'n' ? NW_PGNUM : NW_PGCNT;

			otext(z, p, &t, 1, base);
			z->sp = 0;
			xml_skip(x);
		} else if (xml_is(x, "text:note") || xml_is(x, "draw:frame") || xml_is(x, "office:annotation") ||
			   xml_is(x, "text:tracked-changes") || xml_is(x, "draw:custom-shape") ||
			   xml_is(x, "text:deletion") || xml_is(x, "office:annotation-end") ||
			   xml_is(x, "draw:a") || xml_is(x, "text:ruby-text")) {
			xml_skip(x);
		} else if (x->empty) {
			xml_next(x);
		}
		/* (text:a, text:bookmark..., fields: their text, as it comes) */
	}
}

static void read_par(struct ox *z, struct xml *x, int heading)
{
	struct para *p;
	struct oprops op = z->def;
	int st = 0, l, d = x->depth;
	const char *v = xml_attr(x, "text:style-name", &l);
	struct osty *t = v ? ostyle(z, v, l, 1) : NULL;

	if (heading) {
		int lv = xml_attr_int(x, "text:outline-level", 1);

		st = lv <= 1 ? ST_H1 : lv == 2 ? ST_H2 : ST_H3;
	}
	ostyle_apply(z, t, &op, &st, 0);
	if (z->tdepth && z->row) {
		p = z->row;
		if (p->n && p->t[p->n - 1] != '\t') {
			u8 sp = ' ';

			otext(z, p, &sp, 1, &op);
		}
	} else {
		p = imp_para(z->d);
		if (!p)
			return;
		p->a.style = st;
		p->a.align = op.align != UNSET ? op.align : AL_LEFT;
		p->a.li = op.li != UNSET ? op.li : 0;
		p->a.ri = op.ri != UNSET ? op.ri : 0;
		p->a.fi = op.fi != UNSET ? op.fi : 0;
		p->a.sb = op.sb != UNSET ? (op.sb < 0 ? 0 : op.sb > 255 ? 255 : op.sb) : 0;
		p->a.sa = op.sa != UNSET ? (op.sa < 0 ? 0 : op.sa > 255 ? 255 : op.sa) : 0;
		p->a.ls = op.ls != UNSET && op.ls > 0 ? op.ls : 100;
		p->a.flags = op.pval & op.pset;
		if (z->lvl >= 0) {
			p->a.list = (z->lbullet >> (z->lvl < 16 ? z->lvl : 15)) & 1 ? LI_BULLET : LI_NUMBER;
			p->a.level = z->lvl > 8 ? 8 : z->lvl;
			/* (a list's indents: NugWrite's defaults, by its level) */
			p->a.li = 0, p->a.fi = 0;
		} else if (t && t->list[0]) {
			struct olist *ls = olist_of(z, t->list, strlen(t->list));

			p->a.list = ls && !(ls->bullet & 1) ? LI_NUMBER : LI_BULLET;
		}
		p->r[0].font = op.font != UNSET ? op.font : 0;
		p->r[0].size = op.size != UNSET && op.size > 0 ? op.size : 24;
		p->r[0].flags = op.fval & op.fset;
	}
	z->sp = 1;
	if (x->empty) {
		xml_next(x);
		return;
	}
	read_inline(z, x, p, &op, d);
	/* (a space at its end, folded in: off) */
	if (!z->tdepth && p->n && p->t[p->n - 1] == ' ') {
		p->n--;
		para_merge_runs(p);
		if (!para_runs_ok(p)) {
			struct run *r = &p->r[p->nr - 1];

			if (r->len)
				r->len--;
			para_merge_runs(p);
		}
	}
}

static void read_otext(struct ox *z, struct xml *x, int d);

static void read_list(struct ox *z, struct xml *x)
{
	int d = x->depth, l, save = z->lvl;
	u16 sb = z->lbullet;
	const char *v = xml_attr(x, "text:style-name", &l);

	if (v) {
		struct olist *ls = olist_of(z, v, l);

		if (ls)
			z->lbullet = ls->bullet;
	} else if (z->lvl < 0)
		z->lbullet = 0xFFFF;		/* (no style: bullets) */
	z->lvl++;
	read_otext(z, x, d);
	z->lvl = save;
	z->lbullet = sb;
}

static void read_table(struct ox *z, struct xml *x)
{
	int d = x->depth;

	z->tdepth++;
	if (z->tdepth == 1)
		z->ncol = 0;
	while (xml_next(x) != X_EOF && x->depth >= d) {
		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "table:table-column") && z->tdepth == 1)
			z->ncol += xml_attr_int(x, "table:number-columns-repeated", 1);
		if (xml_is(x, "table:table-row") && z->tdepth == 1) {
			int k, n = z->ncol > 7 ? 7 : z->ncol;

			z->row = imp_para(z->d);
			if (!z->row)
				return;
			z->tcell = 0;
			/* (the columns: tab stops, the text's width shared evenly) */
			z->row->a.tabn = n > 1 ? n - 1 : 0;
			for (k = 1; k < n; k++)
				z->row->a.tab[k - 1] = (z->d->pw - z->d->ml - z->d->mr) * k / n;
		} else if (xml_is(x, "table:table-cell") && z->tdepth == 1) {
			if (z->tcell++ && z->row) {
				u8 tb = '\t';
				struct oprops op = z->def;

				otext(z, z->row, &tb, 1, &op);
			}
			if (x->empty)
				xml_next(x);
		} else if (xml_is(x, "text:p") || xml_is(x, "text:h")) {
			read_par(z, x, 0);
		} else if (xml_is(x, "table:table")) {
			read_table(z, x);
		} else if (xml_is(x, "table:table-column") || xml_is(x, "table:covered-table-cell")) {
			if (x->empty)
				xml_next(x);
		}
	}
	z->tdepth--;
	if (!z->tdepth)
		z->row = NULL;
}

static void read_otext(struct ox *z, struct xml *x, int d)
{
	while (xml_next(x) != X_EOF && x->depth >= d) {
		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "text:p"))
			read_par(z, x, 0);
		else if (xml_is(x, "text:h"))
			read_par(z, x, 1);
		else if (xml_is(x, "text:list"))
			read_list(z, x);
		else if (xml_is(x, "table:table"))
			read_table(z, x);
		else if (xml_is(x, "text:sequence-decls") || xml_is(x, "office:forms") ||
			 xml_is(x, "text:table-of-content-source") || xml_is(x, "text:index-title-template") ||
			 xml_is(x, "text:tracked-changes") || xml_is(x, "draw:frame") ||
			 xml_is(x, "text:variable-decls") || xml_is(x, "text:user-field-decls"))
			xml_skip(x);
		else if (x->empty)
			xml_next(x);
		/* (text:list-item, text:section, text:index-body: what's inside) */
	}
}

static void read_master(struct ox *z, const char *s, unsigned n)
{
	struct xml x;
	int k;

	xml_init(&x, s, n);
	while (xml_next(&x) != X_EOF) {
		if (x.type != X_OPEN)
			continue;
		if (xml_is(&x, "style:master-page")) {
			int d = x.depth;

			while (xml_next(&x) != X_EOF && x.depth >= d) {
				if (x.type != X_OPEN)
					continue;
				k = xml_is(&x, "style:footer") ? 1 : xml_is(&x, "style:header") ? 0 : -1;
				if (k >= 0 && !x.empty) {
					/* its paragraphs: into a document of their own, then one */
					struct doc *body = z->d, *tmp = doc_new();
					int i, j;

					if (!tmp) {
						xml_skip(&x);
						continue;
					}
					memcpy(tmp->fname, body->fname, sizeof(body->fname));
					tmp->nf = body->nf;
					memcpy(tmp->color, body->color, sizeof(body->color));
					tmp->ncolor = body->ncolor;
					z->d = tmp;
					read_otext(z, &x, x.depth);
					memcpy(body->fname, tmp->fname, sizeof(body->fname));
					body->nf = tmp->nf;
					memcpy(body->color, tmp->color, sizeof(body->color));
					body->ncolor = tmp->ncolor;
					z->d = body;
					for (i = 0; i < tmp->np && !tmp->p[i]->n; i++)
						;
					if (i < tmp->np) {
						struct para *one = tmp->p[i];

						for (j = i + 1; j < tmp->np; j++)
							if (tmp->p[j]->n) {
								u8 lb = NW_LB;
								struct doc *c;
								struct pos e, at;

								para_append(one, &lb, 1, run_at(one, one->n));
								at.p = i, at.o = one->n;
								{
									struct pos a = { j, 0 }, b = { j, tmp->p[j]->n };

									c = doc_copy(tmp, a, b);
								}
								if (c) {
									doc_paste(tmp, at, c, &e);
									doc_free(c);
								}
							}
						if (k) {
							para_free(body->ftr);
							body->ftr = one;
						} else {
							para_free(body->hdr);
							body->hdr = one;
						}
						tmp->p[i] = para_new();
					}
					doc_free(tmp);
				} else if (x.empty)
					xml_next(&x);
			}
			break;			/* (the first master page only) */
		}
	}
}

struct doc *read_odt(const u8 *zip, unsigned zn, const char **err)
{
	static struct ox Z;
	struct ox *z = &Z;
	unsigned cn, sn;
	u8 *content = zip_get(zip, zn, "content.xml", &cn), *styles;
	struct xml x;

	if (!content) {
		*err = nw_oom ? "There isn't enough memory to open it." :
		       "It isn't an OpenDocument text (no content.xml in it).";
		return NULL;
	}
	memset(z, 0, sizeof(*z));
	z->d = doc_new();
	z->sty = nw_alloc(NOSTY * sizeof(struct osty));
	if (!z->d || !z->sty) {
		nw_free(content);
		doc_free(z->d);
		nw_free(z->sty);
		return NULL;
	}
	z->lvl = -1;
	op_unset(&z->def);
	z->def.font = doc_font(z->d, "Liberation Serif", -1);
	z->def.size = 24;
	styles = zip_get(zip, zn, "styles.xml", &sn);
	if (styles)
		read_styles_part(z, (const char *)styles, sn, 1);
	read_styles_part(z, (const char *)content, cn, 0);
	xml_init(&x, (const char *)content, cn);
	while (xml_next(&x) != X_EOF)
		if (x.type == X_OPEN && xml_is(&x, "office:text")) {
			read_otext(z, &x, x.depth);
			break;
		}
	if (styles) {
		read_master(z, (const char *)styles, sn);
		nw_free(styles);
	}
	nw_free(content);
	nw_free(z->sty);
	if (nw_oom) {
		doc_free(z->d);
		return NULL;
	}
	imp_finish(z->d);
	return z->d;
}

/* ---- writing ---- */

#define NS_ODF "xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" " \
	"xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" " \
	"xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" " \
	"xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" " \
	"xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" " \
	"xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" " \
	"office:version=\"1.3\""

static const char *const oname[ST_N] = {
	"Standard", "Title", "Subtitle", "Heading_20_1", "Heading_20_2", "Heading_20_3",
	"Quotations", "Preformatted_20_Text",
};
static const char *const odisp[ST_N] = {
	"Default Paragraph Style", "Title", "Subtitle", "Heading 1", "Heading 2", "Heading 3",
	"Quotations", "Preformatted Text",
};

static void w_pt(struct buf *o, const char *attr, int pt)
{
	b_putc(o, ' ');
	b_puts(o, attr);
	b_puts(o, "=\"");
	b_num(o, pt);
	b_puts(o, "pt\"");
}

static void w_fontname(struct buf *o, struct doc *d, int f)
{
	const char *n = f < d->nf ? d->fname[f] : "Liberation Serif";

	b_xml(o, (const u8 *)n, strlen(n));
}

static void w_textprops(struct buf *o, struct doc *d, const struct run *r)
{
	b_puts(o, "<style:text-properties style:font-name=\"");
	w_fontname(o, d, r->font);
	b_puts(o, "\" fo:font-size=\"");
	b_num(o, r->size / 2);
	if (r->size & 1)
		b_puts(o, ".5");
	b_puts(o, "pt\"");
	b_puts(o, r->flags & RF_B ? " fo:font-weight=\"bold\"" : " fo:font-weight=\"normal\"");
	b_puts(o, r->flags & RF_I ? " fo:font-style=\"italic\"" : " fo:font-style=\"normal\"");
	if (r->flags & RF_U)
		b_puts(o, " style:text-underline-style=\"solid\" style:text-underline-width=\"auto\" "
			  "style:text-underline-color=\"font-color\"");
	if (r->flags & RF_S)
		b_puts(o, " style:text-line-through-style=\"solid\"");
	if (r->flags & RF_SUP)
		b_puts(o, " style:text-position=\"super 58%\"");
	if (r->flags & RF_SUB)
		b_puts(o, " style:text-position=\"sub 58%\"");
	if (r->color && r->color < d->ncolor) {
		static const char h[] = "0123456789abcdef";
		u32 c = d->color[r->color];
		int i;

		b_puts(o, " fo:color=\"#");
		for (i = 20; i >= 0; i -= 4)
			b_putc(o, h[c >> i & 15]);
		b_putc(o, '"');
	}
	b_puts(o, "/>");
}

static void w_parprops(struct buf *o, const struct pattr *a)
{
	static const char *const al[] = { "start", "center", "end", "justify" };

	b_puts(o, "<style:paragraph-properties fo:text-align=\"");
	b_puts(o, al[a->align & 3]);
	b_putc(o, '"');
	if (!a->list) {
		w_pt(o, "fo:margin-left", a->li);
		w_pt(o, "fo:text-indent", a->fi);
	}
	w_pt(o, "fo:margin-right", a->ri);
	w_pt(o, "fo:margin-top", a->sb);
	w_pt(o, "fo:margin-bottom", a->sa);
	b_puts(o, " fo:line-height=\"");
	b_num(o, a->ls ? a->ls : 100);
	b_puts(o, "%\"");
	if (a->flags & PF_PAGEBRK)
		b_puts(o, " fo:break-before=\"page\"");
	if (a->flags & PF_KEEPNEXT)
		b_puts(o, " fo:keep-with-next=\"always\"");
	if (a->tabn) {
		int i;

		b_puts(o, "><style:tab-stops>");
		for (i = 0; i < a->tabn; i++) {
			b_puts(o, "<style:tab-stop");
			w_pt(o, "style:position", a->tab[i] - a->li);
			b_puts(o, "/>");
		}
		b_puts(o, "</style:tab-stops></style:paragraph-properties>");
	} else
		b_puts(o, "/>");
}

/* the different looks used: their numbers */
struct looks {
	struct run r[256];
	int nr;
	struct pattr p[256];
	int np;
};

static int look_run(struct looks *L, const struct run *r)
{
	int i;

	for (i = 0; i < L->nr; i++)
		if (L->r[i].font == r->font && L->r[i].size == r->size && L->r[i].flags == r->flags &&
		    L->r[i].color == r->color)
			return i;
	if (L->nr == 256)
		return 0;
	L->r[L->nr] = *r;
	return L->nr++;
}

static int look_par(struct looks *L, const struct pattr *a)
{
	int i;
	struct pattr k = *a;

	k.level = 0;
	for (i = 0; i < L->np; i++)
		if (!memcmp(&L->p[i], &k, sizeof(k)))
			return i;
	if (L->np == 256)
		return 0;
	L->p[L->np] = k;
	return L->np++;
}

static void w_spans(struct buf *o, struct doc *d, struct para *p, struct looks *L)
{
	int k, st = 0;

	for (k = 0; k < p->nr; k++) {
		const struct run *r = &p->r[k];
		int i, sp = 0;

		if (!r->len)
			continue;
		b_puts(o, "<text:span text:style-name=\"T");
		b_num(o, look_run(L, r) + 1);
		b_puts(o, "\">");
		for (i = st; i < st + r->len; i++) {
			int c = p->t[i];

			if (c == ' ') {
				/* (a run of spaces: one, then text:s for the rest) */
				int n = 0;

				while (i + n < st + r->len && p->t[i + n] == ' ')
					n++;
				if (sp || i == 0 || n > 1 || i + n == p->n) {
					int lead = sp || i == 0 || i + n == p->n ? 0 : 1;

					if (lead)
						b_putc(o, ' ');
					b_puts(o, "<text:s text:c=\"");
					b_num(o, n - lead);
					b_puts(o, "\"/>");
				} else
					b_putc(o, ' ');
				i += n - 1;
				sp = 1;
				continue;
			}
			sp = 0;
			if (c == '\t')
				b_puts(o, "<text:tab/>");
			else if (c == NW_LB)
				b_puts(o, "<text:line-break/>");
			else if (c == NW_PGNUM)
				b_puts(o, "<text:page-number text:select-page=\"current\">1</text:page-number>");
			else if (c == NW_PGCNT)
				b_puts(o, "<text:page-count>1</text:page-count>");
			else
				b_xml(o, p->t + i, 1);
		}
		b_puts(o, "</text:span>");
		st += r->len;
	}
}

static void w_font_decls(struct buf *o, struct doc *d)
{
	int i;

	b_puts(o, "<office:font-face-decls>");
	for (i = 0; i < d->nf; i++) {
		int fam = fam_of_name(d->fname[i]);

		b_puts(o, "<style:font-face style:name=\"");
		w_fontname(o, d, i);
		b_puts(o, "\" svg:font-family=\"&apos;");
		w_fontname(o, d, i);
		b_puts(o, "&apos;\" style:font-family-generic=\"");
		b_puts(o, fam == FAM_HELV ? "swiss" : fam == FAM_COUR ? "modern" : "roman");
		b_puts(o, fam == FAM_COUR ? "\" style:font-pitch=\"fixed\"/>" : "\" style:font-pitch=\"variable\"/>");
	}
	b_puts(o, "</office:font-face-decls>");
}

static void w_para(struct buf *o, struct doc *d, struct para *p, struct looks *L)
{
	int h = p->a.style >= ST_H1 && p->a.style <= ST_H3;

	b_puts(o, h ? "<text:h text:style-name=\"P" : "<text:p text:style-name=\"P");
	b_num(o, look_par(L, &p->a) + 1);
	if (h) {
		b_puts(o, "\" text:outline-level=\"");
		b_num(o, p->a.style - ST_H1 + 1);
	}
	b_puts(o, "\">");
	w_spans(o, d, p, L);
	b_puts(o, h ? "</text:h>" : "</text:p>");
}

int write_odt(struct doc *d, struct buf *out)
{
	static struct zipw z;
	static struct looks L;
	struct buf body = { 0 }, con = { 0 }, sty = { 0 };
	int i, lv = -1, kind = 0;
	static const char manifest[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<manifest:manifest xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" manifest:version=\"1.3\">"
		"<manifest:file-entry manifest:full-path=\"/\" manifest:version=\"1.3\" manifest:media-type=\"application/vnd.oasis.opendocument.text\"/>"
		"<manifest:file-entry manifest:full-path=\"content.xml\" manifest:media-type=\"text/xml\"/>"
		"<manifest:file-entry manifest:full-path=\"styles.xml\" manifest:media-type=\"text/xml\"/>"
		"</manifest:manifest>\n";
	static const char mime[] = "application/vnd.oasis.opendocument.text";

	memset(&z, 0, sizeof(z));
	memset(&L, 0, sizeof(L));
	/* the body first (it numbers the looks) */
	for (i = 0; i < d->np; i++) {
		struct para *p = d->p[i];
		int want = p->a.list ? p->a.level : -1;

		/* lists opened and closed to the paragraph's level */
		if (p->a.list && lv >= 0 && kind != p->a.list && want == 0) {
			while (lv >= 0) {
				b_puts(&body, "</text:list-item></text:list>");
				lv--;
			}
		}
		while (lv > want) {
			b_puts(&body, "</text:list-item></text:list>");
			lv--;
		}
		if (want >= 0 && lv == want)
			b_puts(&body, "</text:list-item><text:list-item>");
		while (lv < want) {
			if (lv < 0) {
				kind = p->a.list;
				b_puts(&body, kind == LI_BULLET ? "<text:list text:style-name=\"L1\"><text:list-item>" :
					      "<text:list text:style-name=\"L2\"><text:list-item>");
			} else
				b_puts(&body, "<text:list><text:list-item>");
			lv++;
		}
		w_para(&body, d, p, &L);
		b_putc(&body, '\n');
	}
	while (lv >= 0) {
		b_puts(&body, "</text:list-item></text:list>");
		lv--;
	}

	b_puts(&con, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<office:document-content " NS_ODF ">");
	w_font_decls(&con, d);
	b_puts(&con, "<office:automatic-styles>");
	for (i = 0; i < L.np; i++) {
		b_puts(&con, "<style:style style:name=\"P");
		b_num(&con, i + 1);
		b_puts(&con, "\" style:family=\"paragraph\" style:parent-style-name=\"");
		b_puts(&con, oname[L.p[i].style < ST_N ? L.p[i].style : 0]);
		b_puts(&con, "\">");
		w_parprops(&con, &L.p[i]);
		b_puts(&con, "</style:style>");
	}
	for (i = 0; i < L.nr; i++) {
		b_puts(&con, "<style:style style:name=\"T");
		b_num(&con, i + 1);
		b_puts(&con, "\" style:family=\"text\">");
		w_textprops(&con, d, &L.r[i]);
		b_puts(&con, "</style:style>");
	}
	{
		int k, b;

		for (b = 0; b < 2; b++) {
			b_puts(&con, b ? "<text:list-style style:name=\"L2\">" : "<text:list-style style:name=\"L1\">");
			for (k = 1; k <= 10; k++) {
				static const char *const fmt[3] = { "1", "a", "i" };
				static const char *const bul[3] = { "\xE2\x80\xA2", "\xE2\x97\xA6", "\xE2\x96\xAA" };

				if (b) {
					b_puts(&con, "<text:list-level-style-number text:level=\"");
					b_num(&con, k);
					b_puts(&con, "\" style:num-suffix=\".\" style:num-format=\"");
					b_puts(&con, fmt[(k - 1) % 3]);
					b_puts(&con, "\">");
				} else {
					b_puts(&con, "<text:list-level-style-bullet text:level=\"");
					b_num(&con, k);
					b_puts(&con, "\" text:bullet-char=\"");
					b_puts(&con, bul[(k - 1) % 3]);
					b_puts(&con, "\">");
				}
				b_puts(&con, "<style:list-level-properties text:list-level-position-and-space-mode=\"label-alignment\">"
					     "<style:list-level-label-alignment text:label-followed-by=\"listtab\"");
				w_pt(&con, "text:list-tab-stop-position", 36 * k);
				w_pt(&con, "fo:text-indent", -18);
				w_pt(&con, "fo:margin-left", 36 * k);
				b_puts(&con, "/></style:list-level-properties>");
				b_puts(&con, b ? "</text:list-level-style-number>" : "</text:list-level-style-bullet>");
			}
			b_puts(&con, "</text:list-style>");
		}
	}
	b_puts(&con, "</office:automatic-styles><office:body><office:text>\n");
	b_put(&con, body.p, body.n);
	b_puts(&con, "</office:text></office:body></office:document-content>\n");

	/* styles.xml: the named styles, the page, the header and footer */
	b_puts(&sty, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<office:document-styles " NS_ODF ">");
	w_font_decls(&sty, d);
	b_puts(&sty, "<office:styles>");
	for (i = 0; i < ST_N; i++) {
		struct run r;
		struct pattr a;

		memset(&a, 0, sizeof(a));
		style_run(i, &r, d);
		style_pattr(i, &a);
		b_puts(&sty, "<style:style style:name=\"");
		b_puts(&sty, oname[i]);
		b_puts(&sty, "\" style:display-name=\"");
		b_puts(&sty, odisp[i]);
		b_puts(&sty, "\" style:family=\"paragraph\"");
		if (i)
			b_puts(&sty, " style:parent-style-name=\"Standard\" style:next-style-name=\"Standard\"");
		if (i >= ST_H1 && i <= ST_H3) {
			b_puts(&sty, " style:default-outline-level=\"");
			b_num(&sty, i - ST_H1 + 1);
			b_putc(&sty, '"');
		}
		b_puts(&sty, i >= ST_H1 && i <= ST_H3 ? " style:class=\"text\">" : ">");
		w_parprops(&sty, &a);
		w_textprops(&sty, d, &r);
		b_puts(&sty, "</style:style>");
	}
	b_puts(&sty, "</office:styles><office:automatic-styles>"
		     "<style:page-layout style:name=\"pm1\"><style:page-layout-properties");
	w_pt(&sty, "fo:page-width", d->pw);
	w_pt(&sty, "fo:page-height", d->ph);
	w_pt(&sty, "fo:margin-top", d->hdr && d->hdr->n ? d->mt / 2 : d->mt);
	w_pt(&sty, "fo:margin-bottom", d->ftr && d->ftr->n ? d->mb / 2 : d->mb);
	w_pt(&sty, "fo:margin-left", d->ml);
	w_pt(&sty, "fo:margin-right", d->mr);
	b_puts(&sty, "/>");
	if (d->hdr && d->hdr->n) {
		b_puts(&sty, "<style:header-style><style:header-footer-properties fo:min-height=\"0pt\"");
		w_pt(&sty, "fo:margin-bottom", d->mt / 2 - 14 > 0 ? d->mt / 2 - 14 : 0);
		b_puts(&sty, "/></style:header-style>");
	}
	if (d->ftr && d->ftr->n) {
		b_puts(&sty, "<style:footer-style><style:header-footer-properties fo:min-height=\"0pt\"");
		w_pt(&sty, "fo:margin-top", d->mb / 2 - 14 > 0 ? d->mb / 2 - 14 : 0);
		b_puts(&sty, "/></style:footer-style>");
	}
	b_puts(&sty, "</style:page-layout>");
	{
		struct looks *H = &L;	/* (the header's looks: numbered after the body's) */
		int k;

		(void)H;
		for (k = 0; k < 2; k++) {
			struct para *hp = k ? d->ftr : d->hdr;
			int pi, j;

			if (!hp || !hp->n)
				continue;
			pi = 0;
			b_puts(&sty, "<style:style style:name=\"");
			b_puts(&sty, k ? "MF" : "MH");
			b_puts(&sty, "\" style:family=\"paragraph\" style:parent-style-name=\"Standard\">");
			w_parprops(&sty, &hp->a);
			b_puts(&sty, "</style:style>");
			for (j = 0; j < hp->nr; j++) {
				b_puts(&sty, "<style:style style:name=\"");
				b_puts(&sty, k ? "MFT" : "MHT");
				b_num(&sty, j);
				b_puts(&sty, "\" style:family=\"text\">");
				w_textprops(&sty, d, &hp->r[j]);
				b_puts(&sty, "</style:style>");
			}
			(void)pi;
		}
	}
	b_puts(&sty, "</office:automatic-styles><office:master-styles>"
		     "<style:master-page style:name=\"Standard\" style:page-layout-name=\"pm1\">");
	{
		int k;

		for (k = 0; k < 2; k++) {
			struct para *hp = k ? d->ftr : d->hdr;
			int j, st = 0;

			if (!hp || !hp->n)
				continue;
			b_puts(&sty, k ? "<style:footer><text:p text:style-name=\"MF\">" :
					 "<style:header><text:p text:style-name=\"MH\">");
			for (j = 0; j < hp->nr; j++) {
				int i2;

				b_puts(&sty, "<text:span text:style-name=\"");
				b_puts(&sty, k ? "MFT" : "MHT");
				b_num(&sty, j);
				b_puts(&sty, "\">");
				for (i2 = st; i2 < st + hp->r[j].len; i2++) {
					int c = hp->t[i2];

					if (c == '\t') b_puts(&sty, "<text:tab/>");
					else if (c == NW_LB) b_puts(&sty, "<text:line-break/>");
					else if (c == NW_PGNUM) b_puts(&sty, "<text:page-number text:select-page=\"current\">1</text:page-number>");
					else if (c == NW_PGCNT) b_puts(&sty, "<text:page-count>1</text:page-count>");
					else b_xml(&sty, hp->t + i2, 1);
				}
				b_puts(&sty, "</text:span>");
				st += hp->r[j].len;
			}
			b_puts(&sty, k ? "</text:p></style:footer>" : "</text:p></style:header>");
		}
	}
	b_puts(&sty, "</style:master-page></office:master-styles></office:document-styles>\n");

	zipw_add(&z, "mimetype", (const u8 *)mime, sizeof(mime) - 1);
	zipw_add(&z, "META-INF/manifest.xml", (const u8 *)manifest, sizeof(manifest) - 1);
	zipw_add(&z, "content.xml", con.p, con.n);
	zipw_add(&z, "styles.xml", sty.p, sty.n);
	zipw_end(&z);
	b_free(&body), b_free(&con), b_free(&sty);
	*out = z.out;
	return nw_oom ? -1 : 0;
}
