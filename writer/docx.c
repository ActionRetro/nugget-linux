/*
 * Word's .docx (Office Open XML), read and written.
 *
 * Read: word/document.xml's paragraphs and runs, their looks resolved
 * through word/styles.xml (the defaults, each style's own and what it's
 * based on) to the text's own; Title, Subtitle, Heading 1-3 (4-9 as 3),
 * Quote and code styles known by name; lists by word/numbering.xml
 * (bullets or numbers, by level); the page's size and margins; the
 * default header and footer (one paragraph each, its lines kept); PAGE
 * and NUMPAGES fields. A table's rows become paragraphs, cells apart at
 * tabs. Pictures, text boxes, footnotes and comments are left out.
 *
 * Written: the same, every run's and paragraph's looks given in full
 * (styles.xml has NugWrite's styles, for Word's style list), the members
 * stored (no deflate: Word and LibreOffice read them so).
 */
#include "nw.h"

#define UNSET (-32768)

struct xr { s16 font, size, color; u8 fset, fval; };
struct xp {
	s16 align, li, ri, fi, sb, sa, ls, numid, level;
	u8 fset, fval;
	u8 tabn;
	s16 tab[6];
};
struct xsty {
	char id[32], based[32];
	u8 kind, st, has_num;
	struct xr r;
	struct xp p;
};

#define NSTY 96
struct dx {
	struct doc *d;
	struct xsty *sty;
	int nsty;
	struct xr def_r;
	struct xp def_p;
	struct { s16 num, abs; } nums[128];	/* numId -> abstractNumId */
	int nnums;
	struct { s16 abs; u16 bul; } absl[64];	/* an abstract's levels that are bullets */
	int nabs;
	/* fields */
	int fld, fldkind;
	/* tables */
	int tdepth, tcell, cellhas;
	struct para *row;
	s16 grid[6];
	int ngrid;
};

static void xr_unset(struct xr *r)
{
	r->font = r->size = r->color = UNSET;
	r->fset = r->fval = 0;
}

static void xp_unset(struct xp *p)
{
	p->align = p->li = p->ri = p->fi = p->sb = p->sa = p->ls = p->numid = p->level = UNSET;
	p->fset = p->fval = 0;
	p->tabn = 0;
}

static void xr_over(struct xr *a, const struct xr *b)
{
	if (b->font != UNSET) a->font = b->font;
	if (b->size != UNSET) a->size = b->size;
	if (b->color != UNSET) a->color = b->color;
	a->fval = (a->fval & ~b->fset) | (b->fval & b->fset);
	a->fset |= b->fset;
}

static void xp_over(struct xp *a, const struct xp *b)
{
	if (b->align != UNSET) a->align = b->align;
	if (b->li != UNSET) a->li = b->li;
	if (b->ri != UNSET) a->ri = b->ri;
	if (b->fi != UNSET) a->fi = b->fi;
	if (b->sb != UNSET) a->sb = b->sb;
	if (b->sa != UNSET) a->sa = b->sa;
	if (b->ls != UNSET) a->ls = b->ls;
	if (b->numid != UNSET) a->numid = b->numid;
	if (b->level != UNSET) a->level = b->level;
	a->fval = (a->fval & ~b->fset) | (b->fval & b->fset);
	a->fset |= b->fset;
	if (b->tabn) {
		a->tabn = b->tabn;
		memcpy(a->tab, b->tab, sizeof(a->tab));
	}
}

static int on(struct xml *x)		/* <w:b/>, <w:b w:val="0"/> */
{
	int n;
	const char *v = xml_attr(x, "w:val", &n);

	if (!v)
		return 1;
	return !(n == 1 && v[0] == '0') && !(n == 5 && !memcmp(v, "false", 5)) &&
	       !(n == 3 && !memcmp(v, "off", 3)) && !(n == 4 && !memcmp(v, "none", 4));
}

static u32 hexrgb(const char *v, int n)
{
	u32 c = 0;
	int i;

	if (n != 6)
		return 0;
	for (i = 0; i < 6; i++) {
		int h = v[i];

		c = c << 4 | (h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
	}
	return c;
}

static int vis(struct xml *x, const char *s)	/* w:val is s */
{
	int n;
	const char *v = xml_attr(x, "w:val", &n);

	return v && n == (int)strlen(s) && !memcmp(v, s, n);
}

/* an rPr's children, to its close */
static void read_rpr(struct dx *z, struct xml *x, struct xr *r)
{
	int d = x->depth;

	while (xml_next(x) != X_EOF && x->depth >= d) {
		int n;
		const char *v;

		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "w:rFonts")) {
			if ((v = xml_attr(x, "w:ascii", &n)) || (v = xml_attr(x, "w:hAnsi", &n)))
				r->font = doc_font(z->d, v, n);
			else if (xml_attr(x, "w:asciiTheme", &n)) {
				const char *t = xml_attr(x, "w:asciiTheme", &n);

				/* (a theme's: majorHAnsi the headings' -- Calibri Light, minor Calibri) */
				r->font = doc_font(z->d, t && t[1] == 'a' ? "Calibri Light" : "Calibri", -1);
			}
		} else if (xml_is(x, "w:b")) {
			r->fset |= RF_B, r->fval = on(x) ? r->fval | RF_B : r->fval & ~RF_B;
		} else if (xml_is(x, "w:i")) {
			r->fset |= RF_I, r->fval = on(x) ? r->fval | RF_I : r->fval & ~RF_I;
		} else if (xml_is(x, "w:u")) {
			r->fset |= RF_U, r->fval = on(x) ? r->fval | RF_U : r->fval & ~RF_U;
		} else if (xml_is(x, "w:strike") || xml_is(x, "w:dstrike")) {
			r->fset |= RF_S, r->fval = on(x) ? r->fval | RF_S : r->fval & ~RF_S;
		} else if (xml_is(x, "w:vertAlign")) {
			r->fset |= RF_SUP | RF_SUB;
			r->fval &= ~(RF_SUP | RF_SUB);
			if (vis(x, "superscript"))
				r->fval |= RF_SUP;
			else if (vis(x, "subscript"))
				r->fval |= RF_SUB;
		} else if (xml_is(x, "w:sz")) {
			int s = xml_attr_int(x, "w:val", 24);

			r->size = s < 2 ? 2 : s > 254 ? 254 : s;
		} else if (xml_is(x, "w:color")) {
			v = xml_attr(x, "w:val", &n);
			if (v)
				r->color = n == 4 && !memcmp(v, "auto", 4) ? 0 : doc_color(z->d, hexrgb(v, n));
		}
		if (x->empty)
			xml_next(x);
	}
}

static void read_ppr(struct dx *z, struct xml *x, struct xp *p, char *style)
{
	int d = x->depth;

	while (xml_next(x) != X_EOF && x->depth >= d) {
		int n;
		const char *v;

		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "w:pStyle")) {
			v = xml_attr(x, "w:val", &n);
			if (v && style) {
				if (n > 31)
					n = 31;
				memcpy(style, v, n);
				style[n] = 0;
			}
		} else if (xml_is(x, "w:jc")) {
			p->align = vis(x, "center") ? AL_CENTER : vis(x, "right") || vis(x, "end") ? AL_RIGHT :
				   vis(x, "both") || vis(x, "distribute") ? AL_JUST : AL_LEFT;
		} else if (xml_is(x, "w:ind")) {
			int h;

			if ((v = xml_attr(x, "w:left", &n)) || (v = xml_attr(x, "w:start", &n)))
				p->li = nw_atoi(v, n) / 20;
			if ((v = xml_attr(x, "w:right", &n)) || (v = xml_attr(x, "w:end", &n)))
				p->ri = nw_atoi(v, n) / 20;
			if ((v = xml_attr(x, "w:firstLine", &n)))
				p->fi = nw_atoi(v, n) / 20;
			if ((h = xml_attr_int(x, "w:hanging", UNSET)) != UNSET)
				p->fi = -h / 20;
		} else if (xml_is(x, "w:spacing")) {
			int b = xml_attr_int(x, "w:before", UNSET), a = xml_attr_int(x, "w:after", UNSET);
			int l = xml_attr_int(x, "w:line", UNSET);

			if (b != UNSET) p->sb = b / 20;
			if (a != UNSET) p->sa = a / 20;
			if (l != UNSET) {
				v = xml_attr(x, "w:lineRule", &n);
				if (!v || (n == 4 && !memcmp(v, "auto", 4)))
					p->ls = l * 100 / 240;
				else
					p->ls = 100;
			}
		} else if (xml_is(x, "w:numPr")) {
			int dd = x->depth;

			while (xml_next(x) != X_EOF && x->depth >= dd)
				if (x->type == X_OPEN) {
					if (xml_is(x, "w:ilvl"))
						p->level = xml_attr_int(x, "w:val", 0);
					else if (xml_is(x, "w:numId"))
						p->numid = xml_attr_int(x, "w:val", 0);
				}
			continue;
		} else if (xml_is(x, "w:pageBreakBefore")) {
			p->fset |= PF_PAGEBRK;
			p->fval = on(x) ? p->fval | PF_PAGEBRK : p->fval & ~PF_PAGEBRK;
		} else if (xml_is(x, "w:keepNext")) {
			p->fset |= PF_KEEPNEXT;
			p->fval = on(x) ? p->fval | PF_KEEPNEXT : p->fval & ~PF_KEEPNEXT;
		} else if (xml_is(x, "w:tab")) {
			if (!vis(x, "clear") && p->tabn < 6)
				p->tab[p->tabn++] = xml_attr_int(x, "w:pos", 0) / 20;
		} else if (xml_is(x, "w:rPr") || xml_is(x, "w:sectPr") || xml_is(x, "w:pPrChange")) {
			xml_skip(x);
			continue;
		}
		if (x->empty)
			xml_next(x);
	}
}

static int known_style(const char *name, int n)
{
	static const struct { const char *n; int st; } k[] = {
		{ "title", ST_TITLE }, { "subtitle", ST_SUBTITLE },
		{ "heading 1", ST_H1 }, { "heading 2", ST_H2 }, { "heading 3", ST_H3 },
		{ "heading 4", ST_H3 }, { "heading 5", ST_H3 }, { "heading 6", ST_H3 },
		{ "heading1", ST_H1 }, { "heading2", ST_H2 }, { "heading3", ST_H3 },
		{ "quote", ST_QUOTE }, { "intense quote", ST_QUOTE }, { "block text", ST_QUOTE }, { "blocktext", ST_QUOTE },
		{ "html preformatted", ST_CODE }, { "code", ST_CODE }, { "source code", ST_CODE },
		{ "plain text", ST_CODE }, { "preformatted text", ST_CODE },
	};
	int i;

	for (i = 0; i < (int)(sizeof(k) / sizeof(k[0])); i++)
		if ((int)strlen(k[i].n) == n && !nw_strncasecmp(name, k[i].n, n))
			return k[i].st;
	return ST_NORMAL;
}

static void read_styles(struct dx *z, const char *s, unsigned n)
{
	struct xml x;

	xml_init(&x, s, n);
	while (xml_next(&x) != X_EOF) {
		if (x.type != X_OPEN)
			continue;
		if (xml_is(&x, "w:rPrDefault")) {
			int d = x.depth;

			while (xml_next(&x) != X_EOF && x.depth >= d)
				if (x.type == X_OPEN && xml_is(&x, "w:rPr"))
					read_rpr(z, &x, &z->def_r);
		} else if (xml_is(&x, "w:pPrDefault")) {
			int d = x.depth;

			while (xml_next(&x) != X_EOF && x.depth >= d)
				if (x.type == X_OPEN && xml_is(&x, "w:pPr"))
					read_ppr(z, &x, &z->def_p, NULL);
		} else if (xml_is(&x, "w:style") && z->nsty < NSTY) {
			struct xsty *t = &z->sty[z->nsty];
			int l, d = x.depth;
			const char *v = xml_attr(&x, "w:styleId", &l);

			memset(t, 0, sizeof(*t));
			xr_unset(&t->r);
			xp_unset(&t->p);
			if (v) {
				if (l > 31) l = 31;
				memcpy(t->id, v, l);
			}
			v = xml_attr(&x, "w:type", &l);
			t->kind = v && l == 9 && !memcmp(v, "character", 9) ? 2 :
				  v && l == 9 && !memcmp(v, "paragraph", 9) ? 1 : 0;
			if (x.empty)
				continue;
			while (xml_next(&x) != X_EOF && x.depth >= d) {
				if (x.type != X_OPEN)
					continue;
				if (xml_is(&x, "w:name")) {
					v = xml_attr(&x, "w:val", &l);
					if (v)
						t->st = known_style(v, l);
				} else if (xml_is(&x, "w:basedOn")) {
					v = xml_attr(&x, "w:val", &l);
					if (v) {
						if (l > 31) l = 31;
						memcpy(t->based, v, l);
					}
				} else if (xml_is(&x, "w:rPr")) {
					read_rpr(z, &x, &t->r);
					continue;
				} else if (xml_is(&x, "w:pPr")) {
					read_ppr(z, &x, &t->p, NULL);
					continue;
				}
				if (x.empty)
					xml_next(&x);
			}
			if (t->kind)
				z->nsty++;
		}
	}
}

static struct xsty *style_by_id(struct dx *z, const char *id)
{
	int i;

	if (!id[0])
		return NULL;
	for (i = 0; i < z->nsty; i++)
		if (!strcmp(z->sty[i].id, id))
			return &z->sty[i];
	return NULL;
}

/* a style's looks, what it's based on first */
static void style_apply(struct dx *z, struct xsty *t, struct xr *r, struct xp *p, int depth, int *st)
{
	if (!t || depth > 8)
		return;
	style_apply(z, style_by_id(z, t->based), r, p, depth + 1, st);
	if (r)
		xr_over(r, &t->r);
	if (p)
		xp_over(p, &t->p);
	if (st && t->st)
		*st = t->st;
}

static void read_numbering(struct dx *z, const char *s, unsigned n)
{
	struct xml x;
	int abs = -1, lvl = 0;

	xml_init(&x, s, n);
	while (xml_next(&x) != X_EOF) {
		if (x.type != X_OPEN)
			continue;
		if (xml_is(&x, "w:abstractNum")) {
			abs = -1;
			if (z->nabs < 64) {
				abs = z->nabs++;
				z->absl[abs].abs = xml_attr_int(&x, "w:abstractNumId", -1);
				z->absl[abs].bul = 0;
			}
		} else if (xml_is(&x, "w:lvl"))
			lvl = xml_attr_int(&x, "w:ilvl", 0);
		else if (xml_is(&x, "w:numFmt") && abs >= 0 && lvl < 16) {
			if (vis(&x, "bullet"))
				z->absl[abs].bul |= 1 << lvl;
		} else if (xml_is(&x, "w:num")) {
			int id = xml_attr_int(&x, "w:numId", -1), d = x.depth;

			abs = -1;
			if (x.empty)
				continue;
			while (xml_next(&x) != X_EOF && x.depth >= d)
				if (x.type == X_OPEN && xml_is(&x, "w:abstractNumId") && z->nnums < 128) {
					z->nums[z->nnums].num = id;
					z->nums[z->nnums].abs = xml_attr_int(&x, "w:val", 0);
					z->nnums++;
				}
		}
	}
}

/* a numbering's levels that are bullets (-1: not known) */
static int num_bullets(struct dx *z, int numid)
{
	int i, k;

	for (i = 0; i < z->nnums; i++)
		if (z->nums[i].num == numid)
			for (k = 0; k < z->nabs; k++)
				if (z->absl[k].abs == z->nums[i].abs)
					return z->absl[k].bul;
	return -1;
}

/* ---- the body ---- */

static void ptext(struct dx *z, struct para *p, const u8 *s, int n, struct xr *xr)
{
	struct run r;

	memset(&r, 0, sizeof(r));
	r.font = xr->font != UNSET ? xr->font : 0;
	r.size = xr->size != UNSET ? xr->size : 22;
	r.flags = xr->fval & xr->fset;
	r.color = xr->color != UNSET ? xr->color : 0;
	if (z->tdepth && z->cellhas == 0 && n)
		z->cellhas = 1;
	para_append(p, s, n, &r);
}

static void read_r(struct dx *z, struct xml *x, struct para *p, struct xr *base)
{
	struct xr r = *base, dr;
	int d = x->depth;
	u8 t[160];

	xr_unset(&dr);
	while (xml_next(x) != X_EOF && x->depth >= d) {
		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "w:rPr")) {
			int dd = x->depth;
			struct xr rs;

			/* (its character style first, then its own) */
			xr_unset(&rs);
			{
				struct xml y = *x;
				int l;

				while (xml_next(&y) != X_EOF && y.depth >= dd)
					if (y.type == X_OPEN && xml_is(&y, "w:rStyle")) {
						const char *v = xml_attr(&y, "w:val", &l);
						char id[32];

						if (v) {
							if (l > 31) l = 31;
							memcpy(id, v, l);
							id[l] = 0;
							style_apply(z, style_by_id(z, id), &r, NULL, 0, NULL);
						}
					}
			}
			read_rpr(z, x, &dr);
			xr_over(&r, &dr);
			continue;
		}
		if (xml_is(x, "w:t")) {
			if (x->empty) {
				xml_next(x);
				continue;
			}
			if (xml_next(x) == X_TEXT) {
				const char *s = x->text;
				int left = x->tlen;

				if (z->fld == 3) {		/* (a PAGE field's old result) */
					xml_skip(x);
					continue;
				}
				while (left > 0) {
					int k = left > 150 ? 150 : left, m;

					/* (not cut in an entity or a UTF-8 character) */
					while (k < left && ((s[k] & 0xC0) == 0x80))
						k++;
					{
						int a = k;

						while (a > 0 && k - a < 10 && s[a - 1] != '&' && s[a - 1] != ';')
							a--;
						if (a > 0 && s[a - 1] == '&')
							while (k < left && s[k - 1] != ';')
								k++;
					}
					m = xml_decode(s, k, t, sizeof(t));
					ptext(z, p, t, m, &r);
					s += k;
					left -= k;
				}
			}
			continue;
		}
		if (xml_is(x, "w:tab") || xml_is(x, "w:ptab")) {
			t[0] = '\t';
			ptext(z, p, t, 1, &r);
		} else if (xml_is(x, "w:br") || xml_is(x, "w:cr")) {
			int n;
			const char *v = xml_attr(x, "w:type", &n);

			if (v && n == 4 && !memcmp(v, "page", 4)) {
				p->a.flags |= 0;	/* (the next paragraph's: marked below) */
				z->fldkind |= 0x100;
			} else {
				t[0] = NW_LB;
				ptext(z, p, t, 1, &r);
			}
		} else if (xml_is(x, "w:noBreakHyphen")) {
			t[0] = '-';
			ptext(z, p, t, 1, &r);
		} else if (xml_is(x, "w:sym")) {
			t[0] = 0x95;
			ptext(z, p, t, 1, &r);
		} else if (xml_is(x, "w:fldChar")) {
			int n;
			const char *v = xml_attr(x, "w:fldCharType", &n);

			if (v && n == 5 && !memcmp(v, "begin", 5))
				z->fld = 1, z->fldkind &= 0x100;
			else if (v && n == 8 && !memcmp(v, "separate", 8)) {
				if (z->fldkind & 3) {
					t[0] = (z->fldkind & 3) == 1 ? NW_PGNUM : NW_PGCNT;
					ptext(z, p, t, 1, &r);
					z->fld = 3;
				} else
					z->fld = 2;
			} else if (v && n == 3 && !memcmp(v, "end", 3))
				z->fld = 0, z->fldkind &= 0x100;
		} else if (xml_is(x, "w:instrText")) {
			if (!x->empty && xml_next(x) == X_TEXT) {
				int i;

				for (i = 0; i + 4 <= x->tlen; i++) {
					if (i + 8 <= x->tlen && !memcmp(x->text + i, "NUMPAGES", 8)) {
						z->fldkind = (z->fldkind & 0x100) | 2;
						break;
					}
					if (!memcmp(x->text + i, "PAGE", 4)) {
						z->fldkind = (z->fldkind & 0x100) | 1;
						break;
					}
				}
			}
			xml_skip(x);
			continue;
		} else if (xml_is(x, "w:drawing") || xml_is(x, "w:pict") || xml_is(x, "mc:AlternateContent") ||
			   xml_is(x, "w:object") || xml_is(x, "w:delText") || xml_is(x, "w:footnoteReference") ||
			   xml_is(x, "w:endnoteReference") || xml_is(x, "w:commentReference")) {
			xml_skip(x);
			continue;
		}
		if (x->empty)
			xml_next(x);
	}
}

static void finish_pattr(struct dx *z, struct para *p, struct xp *xp, int st)
{
	struct pattr *a = &p->a;

	a->style = st;
	a->align = xp->align != UNSET ? xp->align : AL_LEFT;
	a->li = xp->li != UNSET ? xp->li : 0;
	a->ri = xp->ri != UNSET ? xp->ri : 0;
	a->fi = xp->fi != UNSET ? xp->fi : 0;
	a->sb = xp->sb != UNSET ? (xp->sb > 255 ? 255 : xp->sb < 0 ? 0 : xp->sb) : 0;
	a->sa = xp->sa != UNSET ? (xp->sa > 255 ? 255 : xp->sa < 0 ? 0 : xp->sa) : 0;
	a->ls = xp->ls != UNSET && xp->ls > 0 ? xp->ls : 100;
	a->flags = xp->fval & xp->fset;
	a->tabn = xp->tabn;
	memcpy(a->tab, xp->tab, sizeof(a->tab));
	if (xp->numid != UNSET && xp->numid > 0) {
		int lv = xp->level != UNSET ? xp->level : 0;
		int bul = num_bullets(z, xp->numid);

		a->level = lv > 8 ? 8 : lv;
		a->list = bul < 0 || (bul >> lv & 1) ? LI_BULLET : LI_NUMBER;
	}
}

/* a w:p: into a new paragraph (or, in a table, the row's) */
static void read_p(struct dx *z, struct xml *x)
{
	struct para *p;
	struct xp xp = z->def_p, dp;
	struct xr xr = z->def_r;
	char style[32] = "";
	int d = x->depth, st = ST_NORMAL;

	if (z->tdepth && z->row) {
		p = z->row;
		if (z->cellhas == 1) {		/* (a cell's next paragraph: after a space) */
			u8 sp = ' ';
			struct xr r2 = xr;

			ptext(z, p, &sp, 1, &r2);
			z->cellhas = 2;
		}
	} else {
		p = imp_para(z->d);
		if (!p)
			return;
		if (z->fldkind & 0x100) {	/* (a page break before it) */
			p->a.flags |= PF_PAGEBRK;
			z->fldkind &= ~0x100;
		}
	}
	xp_unset(&dp);
	{
		struct xsty *dflt = NULL;
		int i;

		for (i = 0; i < z->nsty; i++)	/* (the default paragraph style: Normal) */
			if (z->sty[i].kind == 1 && !strcmp(z->sty[i].id, "Normal"))
				dflt = &z->sty[i];
		if (x->empty) {
			style_apply(z, dflt, &xr, &xp, 0, &st);
			finish_pattr(z, p, &xp, st);
			xml_next(x);
			return;
		}
		while (xml_next(x) != X_EOF && x->depth >= d) {
			if (x->type != X_OPEN)
				continue;
			if (xml_is(x, "w:pPr")) {
				int pb = p->a.flags & PF_PAGEBRK;
				struct xsty *t;

				read_ppr(z, x, &dp, style);
				t = style_by_id(z, style);
				style_apply(z, t ? t : dflt, &xr, &xp, 0, &st);
				xp_over(&xp, &dp);
				if (p != z->row || !p->n)
					finish_pattr(z, p, &xp, st);
				p->a.flags |= pb;
				/* (the empty paragraph's looks: its style's) */
				if (!p->n) {
					p->r[0].font = xr.font != UNSET ? xr.font : 0;
					p->r[0].size = xr.size != UNSET ? xr.size : 22;
					p->r[0].flags = xr.fval & xr.fset;
				}
				dflt = (struct xsty *)1;	/* (applied) */
				continue;
			}
			if (dflt != (struct xsty *)1) {	/* (no pPr: Normal's) */
				style_apply(z, dflt, &xr, &xp, 0, &st);
				if (p != z->row || !p->n)
					finish_pattr(z, p, &xp, st);
				dflt = (struct xsty *)1;
			}
			if (xml_is(x, "w:r")) {
				read_r(z, x, p, &xr);
				if (z->fldkind & 0x100 && !z->tdepth) {
					/* a page break inside: the rest a new paragraph */
					struct pattr a = p->a;

					z->fldkind &= ~0x100;
					p = imp_para(z->d);
					if (!p)
						return;
					p->a = a;
					p->a.flags |= PF_PAGEBRK;
				}
				continue;
			}
			if (xml_is(x, "w:fldSimple")) {
				int n, i;
				const char *v = xml_attr(x, "w:instr", &n);

				for (i = 0; v && i + 4 <= n; i++)
					if (!memcmp(v + i, "PAGE", 4)) {
						u8 c = i + 8 <= n && !memcmp(v + i, "NUMPAGES", 8) ? NW_PGCNT : NW_PGNUM;

						if (i >= 3 && !memcmp(v + i - 3, "NUM", 3))
							c = NW_PGCNT;
						ptext(z, p, &c, 1, &xr);
						break;
					}
				if (v && i + 4 <= n) {
					xml_skip(x);
					continue;
				}
				/* (another field: its result, below) */
			}
			if (xml_is(x, "w:del") || xml_is(x, "w:moveFrom") || xml_is(x, "w:commentRangeStart") ||
			    xml_is(x, "m:oMath") || xml_is(x, "m:oMathPara")) {
				xml_skip(x);
				continue;
			}
			/* (w:hyperlink, w:ins, w:smartTag, w:sdt...: their runs read as they come) */
			if (x->empty)
				xml_next(x);
		}
		if (dflt != (struct xsty *)1) {
			style_apply(z, dflt, &xr, &xp, 0, &st);
			finish_pattr(z, p, &xp, st);
		}
	}
}

static void read_tbl(struct dx *z, struct xml *x);

/* elements to their close at depth d: paragraphs, tables, the section */
static void read_block(struct dx *z, struct xml *x, int d)
{
	while (xml_next(x) != X_EOF && x->depth >= d) {
		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "w:p")) {
			read_p(z, x);
		} else if (xml_is(x, "w:tbl")) {
			read_tbl(z, x);
		} else if (xml_is(x, "w:sectPr")) {
			int dd = x->depth;

			while (xml_next(x) != X_EOF && x->depth >= dd) {
				if (x->type != X_OPEN)
					continue;
				if (xml_is(x, "w:pgSz")) {
					int w = xml_attr_int(x, "w:w", 12240), h = xml_attr_int(x, "w:h", 15840);

					if (w > 2000 && h > 2000)
						z->d->pw = w / 20, z->d->ph = h / 20;
				} else if (xml_is(x, "w:pgMar")) {
					z->d->mt = xml_attr_int(x, "w:top", 1440) / 20;
					z->d->mb = xml_attr_int(x, "w:bottom", 1440) / 20;
					z->d->ml = xml_attr_int(x, "w:left", 1440) / 20;
					z->d->mr = xml_attr_int(x, "w:right", 1440) / 20;
					if (z->d->mt < 0) z->d->mt = -z->d->mt;
					if (z->d->mb < 0) z->d->mb = -z->d->mb;
				}
			}
		} else if (xml_is(x, "w:bookmarkStart") || xml_is(x, "w:bookmarkEnd")) {
			if (x->empty)
				xml_next(x);
		} else if (xml_is(x, "w:sdtPr") || xml_is(x, "w:sdtEndPr") || xml_is(x, "w:tblPr")) {
			xml_skip(x);
		}
		/* (w:sdt, w:sdtContent, w:customXml: what's inside, as it comes) */
	}
}

static void read_tbl(struct dx *z, struct xml *x)
{
	int d = x->depth, k, acc = 0;

	z->tdepth++;
	if (z->tdepth == 1)
		z->ngrid = 0;
	while (xml_next(x) != X_EOF && x->depth >= d) {
		if (x->type != X_OPEN)
			continue;
		if (xml_is(x, "w:gridCol") && z->tdepth == 1) {
			acc += xml_attr_int(x, "w:w", 1440) / 20;
			if (z->ngrid < 6)
				z->grid[z->ngrid++] = acc;
		} else if (xml_is(x, "w:tr") && z->tdepth == 1) {
			z->row = imp_para(z->d);
			if (!z->row)
				return;
			z->tcell = 0;
		} else if (xml_is(x, "w:tc") && z->tdepth == 1) {
			if (z->tcell++ && z->row) {
				struct xr r = z->def_r;
				u8 tb = '\t';

				ptext(z, z->row, &tb, 1, &r);
			}
			z->cellhas = 0;
		} else if (xml_is(x, "w:p")) {
			read_p(z, x);
			if (z->row && z->cellhas)
				z->cellhas = 1;
			if (z->row) {			/* the grid's columns: its tab stops */
				z->row->a.tabn = z->ngrid > 1 ? z->ngrid - 1 : 0;
				for (k = 0; k < z->row->a.tabn; k++)
					z->row->a.tab[k] = z->grid[k];
				z->row->a.list = 0;
			}
		} else if (xml_is(x, "w:tbl")) {
			read_tbl(z, x);
		} else if (xml_is(x, "w:tblPr") || xml_is(x, "w:trPr") || xml_is(x, "w:tcPr")) {
			xml_skip(x);
		}
	}
	z->tdepth--;
	if (!z->tdepth)
		z->row = NULL;
}

/* the relationship's file, by its id, for the header and footer */
static int rel_target(const char *rels, unsigned n, const char *id, int idl, char *out)
{
	struct xml x;

	if (!rels)
		return 0;
	xml_init(&x, rels, n);
	while (xml_next(&x) != X_EOF)
		if (x.type == X_OPEN && xml_is(&x, "Relationship")) {
			int l, tl;
			const char *v = xml_attr(&x, "Id", &l), *t = xml_attr(&x, "Target", &tl);

			if (v && t && l == idl && !memcmp(v, id, l) && tl < 60) {
				if (t[0] == '/') {
					memcpy(out, t + 1, tl - 1);
					out[tl - 1] = 0;
				} else {
					memcpy(out, "word/", 5);
					memcpy(out + 5, t, tl);
					out[5 + tl] = 0;
				}
				return 1;
			}
		}
	return 0;
}

static void read_hf(struct dx *z, const u8 *zip, unsigned zn, const char *rels, unsigned rn,
		    const char *doc, unsigned dn)
{
	struct xml x;
	int k;

	xml_init(&x, doc, dn);
	while (xml_next(&x) != X_EOF) {
		const char *v, *id;
		int n, il;

		if (x.type != X_OPEN || !(xml_is(&x, "w:headerReference") || xml_is(&x, "w:footerReference")))
			continue;
		v = xml_attr(&x, "w:type", &n);
		id = xml_attr(&x, "r:id", &il);
		k = x.name[2] == 'f';
		if (id && (!v || (n == 7 && !memcmp(v, "default", 7)))) {
			char path[72];
			unsigned hn;
			u8 *h;

			if (!rel_target(rels, rn, id, il, path))
				continue;
			h = zip_get(zip, zn, path, &hn);
			if (h) {
				/* its paragraphs read as the body's, then made one */
				struct doc *body = z->d, *tmp = doc_new();

				if (tmp) {
					struct xml y;
					int i;

					memcpy(tmp->fname, body->fname, sizeof(body->fname));
					tmp->nf = body->nf;
					memcpy(tmp->color, body->color, sizeof(body->color));
					tmp->ncolor = body->ncolor;
					z->d = tmp;
					xml_init(&y, (const char *)h, hn);
					read_block(z, &y, 0);
					memcpy(body->fname, tmp->fname, sizeof(body->fname));
					body->nf = tmp->nf;
					memcpy(body->color, tmp->color, sizeof(body->color));
					body->ncolor = tmp->ncolor;
					z->d = body;
					/* (the first with text, the others' lines after it) */
					for (i = 0; i < tmp->np && !tmp->p[i]->n; i++)
						;
					if (i < tmp->np) {
						struct para **slot = k ? &body->ftr : &body->hdr, *one = tmp->p[i];
						int j;

						for (j = i + 1; j < tmp->np; j++)
							if (tmp->p[j]->n) {
								u8 lb = NW_LB;

								para_append(one, &lb, 1, run_at(one, one->n));
								/* (its runs joined on) */
								{
									struct pos at = { i, one->n };
									struct doc *c = doc_copy(tmp, (struct pos){ j, 0 },
												 (struct pos){ j, tmp->p[j]->n });
									struct pos e;

									if (c) {
										doc_paste(tmp, at, c, &e);
										doc_free(c);
									}
									one = tmp->p[i];
								}
							}
						para_free(*slot);
						*slot = one;
						tmp->p[i] = para_new();
					}
					doc_free(tmp);
				}
				nw_free(h);
			}
		}
	}
}

struct doc *read_docx(const u8 *zip, unsigned zn, const char **err)
{
	static struct dx Z;
	struct dx *z = &Z;
	unsigned n, sn, nn, rn;
	u8 *doc = zip_get(zip, zn, "word/document.xml", &n), *st, *num, *rels;
	struct xml x;

	if (!doc) {
		*err = nw_oom ? "There isn't enough memory to open it." :
		       "It isn't a Word document (no word/document.xml in it).";
		return NULL;
	}
	memset(z, 0, sizeof(*z));
	z->d = doc_new();
	z->sty = nw_alloc(NSTY * sizeof(struct xsty));
	if (!z->d || !z->sty) {
		nw_free(doc);
		doc_free(z->d);
		nw_free(z->sty);
		return NULL;
	}
	xr_unset(&z->def_r);
	xp_unset(&z->def_p);
	z->def_r.font = doc_font(z->d, "Times New Roman", -1);
	z->def_r.size = 20;		/* (Word's own default: 10 point) */
	st = zip_get(zip, zn, "word/styles.xml", &sn);
	if (st) {
		read_styles(z, (const char *)st, sn);
		nw_free(st);
	}
	num = zip_get(zip, zn, "word/numbering.xml", &nn);
	if (num) {
		read_numbering(z, (const char *)num, nn);
		nw_free(num);
	}
	xml_init(&x, (const char *)doc, n);
	read_block(z, &x, 0);
	rels = zip_get(zip, zn, "word/_rels/document.xml.rels", &rn);
	read_hf(z, zip, zn, (const char *)rels, rn, (const char *)doc, n);
	nw_free(rels);
	nw_free(doc);
	nw_free(z->sty);
	if (nw_oom) {
		doc_free(z->d);
		return NULL;
	}
	imp_finish(z->d);
	return z->d;
}

/* ---- writing ---- */

static const char *const style_id[ST_N] = {
	"Normal", "Title", "Subtitle", "Heading1", "Heading2", "Heading3", "Quote", "Code",
};

static void w_rpr(struct doc *d, struct buf *o, const struct run *r)
{
	const char *f = r->font < d->nf ? d->fname[r->font] : "Times New Roman";

	b_puts(o, "<w:rPr><w:rFonts w:ascii=\"");
	b_xml(o, (const u8 *)f, strlen(f));
	b_puts(o, "\" w:hAnsi=\"");
	b_xml(o, (const u8 *)f, strlen(f));
	b_puts(o, "\" w:cs=\"");
	b_xml(o, (const u8 *)f, strlen(f));
	b_puts(o, "\"/>");
	b_puts(o, r->flags & RF_B ? "<w:b/>" : "<w:b w:val=\"0\"/>");
	b_puts(o, r->flags & RF_I ? "<w:i/>" : "<w:i w:val=\"0\"/>");
	if (r->flags & RF_S)
		b_puts(o, "<w:strike/>");
	if (r->color && r->color < d->ncolor) {
		static const char h[] = "0123456789ABCDEF";
		u32 c = d->color[r->color];
		int i;

		b_puts(o, "<w:color w:val=\"");
		for (i = 20; i >= 0; i -= 4)
			b_putc(o, h[c >> i & 15]);
		b_puts(o, "\"/>");
	}
	b_puts(o, "<w:sz w:val=\"");
	b_num(o, r->size);
	b_puts(o, "\"/><w:szCs w:val=\"");
	b_num(o, r->size);
	b_puts(o, "\"/>");
	if (r->flags & RF_U)
		b_puts(o, "<w:u w:val=\"single\"/>");
	if (r->flags & (RF_SUP | RF_SUB))
		b_puts(o, r->flags & RF_SUP ? "<w:vertAlign w:val=\"superscript\"/>" :
					    "<w:vertAlign w:val=\"subscript\"/>");
	b_puts(o, "</w:rPr>");
}

static void w_text(struct buf *o, const u8 *s, int n, int *open)
{
	int i;

	for (i = 0; i < n; i++) {
		int c = s[i];

		if (c == '\t' || c == NW_LB || c == NW_PGNUM || c == NW_PGCNT) {
			if (*open)
				b_puts(o, "</w:t>"), *open = 0;
			if (c == '\t')
				b_puts(o, "<w:tab/>");
			else if (c == NW_LB)
				b_puts(o, "<w:br/>");
			continue;
		}
		if (!*open)
			b_puts(o, "<w:t xml:space=\"preserve\">"), *open = 1;
		b_xml(o, s + i, 1);
	}
	if (*open)
		b_puts(o, "</w:t>"), *open = 0;
}

static void w_runs(struct doc *d, struct buf *o, struct para *p)
{
	int k, st = 0;

	for (k = 0; k < p->nr; k++) {
		const struct run *r = &p->r[k];
		int i, a = st, open = 0;

		/* (fields apart: a run of their own, PAGE or NUMPAGES) */
		for (i = st; i <= st + r->len; i++) {
			if (i < st + r->len && p->t[i] != NW_PGNUM && p->t[i] != NW_PGCNT)
				continue;
			if (i > a) {
				b_puts(o, "<w:r>");
				w_rpr(d, o, r);
				w_text(o, p->t + a, i - a, &open);
				b_puts(o, "</w:r>");
			}
			if (i < st + r->len) {
				b_puts(o, "<w:fldSimple w:instr=\"");
				b_puts(o, p->t[i] == NW_PGNUM ? " PAGE " : " NUMPAGES ");
				b_puts(o, "\"><w:r>");
				w_rpr(d, o, r);
				b_puts(o, "<w:t>1</w:t></w:r></w:fldSimple>");
			}
			a = i + 1;
		}
		st += r->len;
	}
}

static void w_ppr(struct doc *d, struct buf *o, struct para *p, int numid)
{
	static const char *const jc[] = { "left", "center", "right", "both" };
	struct pattr *a = &p->a;
	int i;

	(void)d;
	b_puts(o, "<w:pPr>");
	if (a->style) {
		b_puts(o, "<w:pStyle w:val=\"");
		b_puts(o, style_id[a->style]);
		b_puts(o, "\"/>");
	}
	if (a->flags & PF_KEEPNEXT)
		b_puts(o, "<w:keepNext/>");
	if (a->flags & PF_PAGEBRK)
		b_puts(o, "<w:pageBreakBefore/>");
	if (a->list) {
		b_puts(o, "<w:numPr><w:ilvl w:val=\"");
		b_num(o, a->level);
		b_puts(o, "\"/><w:numId w:val=\"");
		b_num(o, numid);
		b_puts(o, "\"/></w:numPr>");
	}
	if (a->tabn) {
		b_puts(o, "<w:tabs>");
		for (i = 0; i < a->tabn; i++) {
			b_puts(o, "<w:tab w:val=\"left\" w:pos=\"");
			b_num(o, a->tab[i] * 20);
			b_puts(o, "\"/>");
		}
		b_puts(o, "</w:tabs>");
	}
	b_puts(o, "<w:spacing w:before=\"");
	b_num(o, a->sb * 20);
	b_puts(o, "\" w:after=\"");
	b_num(o, a->sa * 20);
	b_puts(o, "\" w:line=\"");
	b_num(o, (a->ls ? a->ls : 100) * 240 / 100);
	b_puts(o, "\" w:lineRule=\"auto\"/>");
	{
		int li = a->li, fi = a->fi;

		if (a->list && li <= 0)
			li = 36 * (a->level + 1);
		if (a->list && fi >= 0)
			fi = -18;
		b_puts(o, "<w:ind w:left=\"");
		b_num(o, li * 20);
		b_puts(o, "\" w:right=\"");
		b_num(o, a->ri * 20);
		b_puts(o, fi < 0 ? "\" w:hanging=\"" : "\" w:firstLine=\"");
		b_num(o, (fi < 0 ? -fi : fi) * 20);
		b_puts(o, "\"/>");
	}
	b_puts(o, "<w:jc w:val=\"");
	b_puts(o, jc[a->align & 3]);
	b_puts(o, "\"/>");
	b_puts(o, "</w:pPr>");
}

#define NS_W "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" " \
	     "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""

static void w_hf(struct doc *d, struct buf *o, struct para *p, int ftr)
{
	b_puts(o, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n");
	b_puts(o, ftr ? "<w:ftr " NS_W ">" : "<w:hdr " NS_W ">");
	b_puts(o, "<w:p>");
	w_ppr(d, o, p, 0);
	w_runs(d, o, p);
	b_puts(o, "</w:p>");
	b_puts(o, ftr ? "</w:ftr>" : "</w:hdr>");
}

static void w_style(struct doc *d, struct buf *o, int st)
{
	struct run r;
	struct para tmp;

	memset(&tmp, 0, sizeof(tmp));
	style_run(st, &r, d);
	style_pattr(st, &tmp.a);
	tmp.a.style = 0;		/* (no pStyle in a style) */
	b_puts(o, "<w:style w:type=\"paragraph\" w:styleId=\"");
	b_puts(o, style_id[st]);
	b_puts(o, st ? "\">" : "\" w:default=\"1\">");
	b_puts(o, "<w:name w:val=\"");
	b_puts(o, st == ST_NORMAL ? "Normal" : st == ST_H1 ? "heading 1" : st == ST_H2 ? "heading 2" :
	       st == ST_H3 ? "heading 3" : st_name[st]);
	b_puts(o, "\"/>");
	if (st)
		b_puts(o, "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>");
	else
		b_puts(o, "<w:qFormat/>");
	w_ppr(d, o, &tmp, 0);
	w_rpr(d, o, &r);
	b_puts(o, "</w:style>");
}

int write_docx(struct doc *d, struct buf *out)
{
	static struct zipw z;
	struct buf doc = { 0 }, sty = { 0 }, num = { 0 }, hdr = { 0 }, ftr = { 0 }, rels = { 0 }, ct = { 0 };
	int i, numid = 2, inlist = 0, hasnum = 0;

	memset(&z, 0, sizeof(z));
	b_puts(&doc, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
		     "<w:document " NS_W "><w:body>\n");
	for (i = 0; i < d->np; i++) {
		struct para *p = d->p[i];

		/* (a new numbered list: a numbering of its own, from 1) */
		if (p->a.list == LI_NUMBER && inlist != LI_NUMBER && (!p->a.level || !inlist))
			numid++;
		if (p->a.list || p->n)
			inlist = p->a.list;
		if (p->a.list)
			hasnum = 1;
		b_puts(&doc, "<w:p>");
		w_ppr(d, &doc, p, p->a.list == LI_BULLET ? 1 : numid);
		w_runs(d, &doc, p);
		b_puts(&doc, "</w:p>\n");
	}
	b_puts(&doc, "<w:sectPr>");
	if (d->hdr && d->hdr->n)
		b_puts(&doc, "<w:headerReference w:type=\"default\" r:id=\"rIdH\"/>");
	if (d->ftr && d->ftr->n)
		b_puts(&doc, "<w:footerReference w:type=\"default\" r:id=\"rIdF\"/>");
	b_puts(&doc, "<w:pgSz w:w=\"");
	b_num(&doc, d->pw * 20);
	b_puts(&doc, "\" w:h=\"");
	b_num(&doc, d->ph * 20);
	b_puts(&doc, "\"/><w:pgMar w:top=\"");
	b_num(&doc, d->mt * 20);
	b_puts(&doc, "\" w:right=\"");
	b_num(&doc, d->mr * 20);
	b_puts(&doc, "\" w:bottom=\"");
	b_num(&doc, d->mb * 20);
	b_puts(&doc, "\" w:left=\"");
	b_num(&doc, d->ml * 20);
	b_puts(&doc, "\" w:header=\"720\" w:footer=\"720\" w:gutter=\"0\"/></w:sectPr>\n</w:body></w:document>\n");

	b_puts(&sty, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:styles " NS_W ">"
		     "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"");
	b_xml(&sty, (const u8 *)d->fname[0], strlen(d->fname[0]));
	b_puts(&sty, "\" w:hAnsi=\"");
	b_xml(&sty, (const u8 *)d->fname[0], strlen(d->fname[0]));
	b_puts(&sty, "\"/><w:sz w:val=\"24\"/></w:rPr></w:rPrDefault><w:pPrDefault/></w:docDefaults>");
	for (i = 0; i < ST_N; i++)
		w_style(d, &sty, i);
	b_puts(&sty, "</w:styles>\n");

	if (hasnum) {
		static const char *const bul[3] = { "\xE2\x80\xA2", "o", "\xE2\x80\x93" };
		static const char *const fmt[3] = { "decimal", "lowerLetter", "lowerRoman" };
		int k, a;

		b_puts(&num, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:numbering " NS_W ">");
		for (a = 0; a < 2; a++) {
			b_puts(&num, "<w:abstractNum w:abstractNumId=\"");
			b_num(&num, a);
			b_puts(&num, "\"><w:multiLevelType w:val=\"hybridMultilevel\"/>");
			for (k = 0; k < 9; k++) {
				b_puts(&num, "<w:lvl w:ilvl=\"");
				b_num(&num, k);
				b_puts(&num, "\"><w:start w:val=\"1\"/><w:numFmt w:val=\"");
				b_puts(&num, a ? fmt[k % 3] : "bullet");
				b_puts(&num, "\"/><w:lvlText w:val=\"");
				if (a) {
					b_putc(&num, '%');
					b_num(&num, k + 1);
					b_putc(&num, '.');
				} else
					b_puts(&num, bul[k % 3]);
				b_puts(&num, "\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"");
				b_num(&num, 720 * (k + 1));
				b_puts(&num, "\" w:hanging=\"360\"/></w:pPr></w:lvl>");
			}
			b_puts(&num, "</w:abstractNum>");
		}
		b_puts(&num, "<w:num w:numId=\"1\"><w:abstractNumId w:val=\"0\"/></w:num>");
		for (k = 3; k <= numid; k++) {
			b_puts(&num, "<w:num w:numId=\"");
			b_num(&num, k);
			b_puts(&num, "\"><w:abstractNumId w:val=\"1\"/><w:lvlOverride w:ilvl=\"0\">"
				     "<w:startOverride w:val=\"1\"/></w:lvlOverride></w:num>");
		}
		b_puts(&num, "</w:numbering>\n");
	}
	if (d->hdr && d->hdr->n)
		w_hf(d, &hdr, d->hdr, 0);
	if (d->ftr && d->ftr->n)
		w_hf(d, &ftr, d->ftr, 1);

	b_puts(&ct, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
		    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
		    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
		    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
		    "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
		    "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>");
	if (num.n)
		b_puts(&ct, "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>");
	if (hdr.n)
		b_puts(&ct, "<Override PartName=\"/word/header1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml\"/>");
	if (ftr.n)
		b_puts(&ct, "<Override PartName=\"/word/footer1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml\"/>");
	b_puts(&ct, "</Types>\n");

	b_puts(&rels, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
		      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
		      "<Relationship Id=\"rIdS\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>");
	if (num.n)
		b_puts(&rels, "<Relationship Id=\"rIdN\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering\" Target=\"numbering.xml\"/>");
	if (hdr.n)
		b_puts(&rels, "<Relationship Id=\"rIdH\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/header\" Target=\"header1.xml\"/>");
	if (ftr.n)
		b_puts(&rels, "<Relationship Id=\"rIdF\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer\" Target=\"footer1.xml\"/>");
	b_puts(&rels, "</Relationships>\n");

	{
		static const char root[] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
			"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
			"<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
			"</Relationships>\n";

		zipw_add(&z, "[Content_Types].xml", ct.p, ct.n);
		zipw_add(&z, "_rels/.rels", (const u8 *)root, sizeof(root) - 1);
		zipw_add(&z, "word/document.xml", doc.p, doc.n);
		zipw_add(&z, "word/styles.xml", sty.p, sty.n);
		if (num.n)
			zipw_add(&z, "word/numbering.xml", num.p, num.n);
		if (hdr.n)
			zipw_add(&z, "word/header1.xml", hdr.p, hdr.n);
		if (ftr.n)
			zipw_add(&z, "word/footer1.xml", ftr.p, ftr.n);
		zipw_add(&z, "word/_rels/document.xml.rels", rels.p, rels.n);
		zipw_end(&z);
	}
	b_free(&doc), b_free(&sty), b_free(&num), b_free(&hdr), b_free(&ftr), b_free(&rels), b_free(&ct);
	*out = z.out;
	return nw_oom ? -1 : 0;
}
