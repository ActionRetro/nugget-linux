/*
 * Rich Text Format, read and written: fonts and colors by their tables,
 * the characters' looks (\b \i \ul \strike \super \sub \fs \f \cf), the
 * paragraphs' (\ql..\qj, indents, spacing, \pagebb, tab stops, the style
 * by its name in the stylesheet), lists (\pntext and \listtext labels
 * passed over; bullets or numbers from them, \ls's level \ilvl), \line,
 * \tab, \page, \'hh and \u. Everything else's group is passed over.
 */
#include "nw.h"

struct rstate {
	struct run r;
	int skip;		/* a destination passed over */
	int dest;		/* (0 text, 1 fonttbl, 2 colortbl, 3 stylesheet, 4 listtext, 5 header, 6 footer) */
	int uc;
};

struct rtf {
	struct doc *d;
	struct para *p;
	struct pattr pa;
	struct rstate st[48];
	int sp;
	int fmap[64];		/* \fN: the document's font */
	int ftmp_n;		/* (the font table: the one being named) */
	char fname[40];
	int fnl;
	u32 colors[NW_NCOLOR];
	int nc, cr, cg, cb;
	char sname[40];		/* the stylesheet: a style's name */
	int snl, scur;
	u8 smap[256];		/* \sN: our style */
	int listtext;		/* the label passed over: a bullet or a number */
	int skipn;		/* \uN's fallback characters to pass over */
	int cell;
	u8 buf[128];
	int bn;
	struct para *hf;	/* (in a header or footer: the body's paragraph) */
	int fldskip;		/* a PAGE field's result: passed over */
};

static void flush(struct rtf *t)
{
	if (t->bn && t->p)
		para_append(t->p, t->buf, t->bn, &t->st[t->sp].r);
	t->bn = 0;
}

static void putch(struct rtf *t, int c)
{
	struct rstate *s = &t->st[t->sp];

	if (t->skipn > 0) {
		t->skipn--;
		return;
	}
	if (s->skip)
		return;
	switch (s->dest) {
	case 1:
		if (c == ';') {
			t->fname[t->fnl] = 0;
			if (t->ftmp_n >= 0 && t->ftmp_n < 64)
				t->fmap[t->ftmp_n] = doc_font(t->d, t->fname, t->fnl);
			t->fnl = 0;
		} else if (t->fnl < 39 && c >= ' ')
			t->fname[t->fnl++] = c;
		return;
	case 2:
		if (c == ';') {
			if (t->nc < NW_NCOLOR)
				t->colors[t->nc++] = (u32)t->cr << 16 | t->cg << 8 | t->cb;
			t->cr = t->cg = t->cb = 0;
		}
		return;
	case 3:
		if (c == ';') {
			int st = ST_NORMAL;

			t->sname[t->snl] = 0;
			if (!nw_strncasecmp(t->sname, "heading 1", 9) || !nw_strncasecmp(t->sname, "heading1", 8))
				st = ST_H1;
			else if (!nw_strncasecmp(t->sname, "heading 2", 9) || !nw_strncasecmp(t->sname, "heading2", 8))
				st = ST_H2;
			else if (!nw_strncasecmp(t->sname, "heading", 7))
				st = ST_H3;
			else if (!nw_strncasecmp(t->sname, "title", 5))
				st = ST_TITLE;
			else if (!nw_strncasecmp(t->sname, "subtitle", 8))
				st = ST_SUBTITLE;
			else if (!nw_strncasecmp(t->sname, "quot", 4) || !nw_strncasecmp(t->sname, "block", 5))
				st = ST_QUOTE;
			else if (!nw_strncasecmp(t->sname, "code", 4) || !nw_strncasecmp(t->sname, "html pre", 8) ||
				 !nw_strncasecmp(t->sname, "preformatted", 12))
				st = ST_CODE;
			if (t->scur >= 0 && t->scur < 256)
				t->smap[t->scur] = st;
			t->snl = 0;
		} else if (t->snl < 39 && c >= ' ')
			t->sname[t->snl++] = c;
		return;
	case 4:
		if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z' && c != 'o') || (c >= 'A' && c <= 'Z'))
			t->listtext = LI_NUMBER;
		else if (!t->listtext && c > ' ')
			t->listtext = LI_BULLET;
		return;
	}
	if (!t->p)
		return;
	t->buf[t->bn++] = c;
	if (t->bn == sizeof(t->buf))
		flush(t);
}

static void new_para(struct rtf *t)
{
	flush(t);
	if (t->hf) {			/* (a header's paragraphs: one, its lines) */
		if (t->p->n)
			putch(t, NW_LB);
		return;
	}
	t->p->a = t->pa;
	if (t->listtext)		/* (its label says which) */
		t->p->a.list = t->listtext;
	t->listtext = 0;
	t->p = imp_para(t->d);
	if (t->p) {
		t->p->r[0] = t->st[t->sp].r;
		t->p->r[0].len = 0;
	}
}

static void pard(struct rtf *t)
{
	memset(&t->pa, 0, sizeof(t->pa));
	t->pa.ls = 100;
}

static void word(struct rtf *t, const char *w, int wl, int has, int v)
{
	struct rstate *s = &t->st[t->sp];
	struct run *r = &s->r;
	struct pattr *a = &t->pa;

#define W(x) (wl == (int)sizeof(x) - 1 && !memcmp(w, x, wl))
	if (t->skipn > 0 && !W("par")) {	/* (a \u's fallback: a control word is one) */
		t->skipn--;
		return;
	}
	if (s->skip)
		return;
	if (s->dest == 2) {
		if (W("red")) t->cr = v;
		else if (W("green")) t->cg = v;
		else if (W("blue")) t->cb = v;
		return;
	}
	if (s->dest == 1) {
		if (W("f"))
			t->ftmp_n = v, t->fnl = 0;
		return;
	}
	if (s->dest == 3) {
		if (W("s"))
			t->scur = v, t->snl = 0;
		else if (W("cs") || W("ds") || W("ts"))
			t->scur = -1, t->snl = 0;
		return;
	}
	if (W("fonttbl")) { s->dest = 1; return; }
	if (W("colortbl")) { s->dest = 2; t->nc = 0; return; }
	if (W("stylesheet")) { s->dest = 3; return; }
	if (W("pntext") || W("listtext")) { s->dest = 4; return; }
	if (W("header") || W("headerr") || W("footer") || W("footerr")) {
		int ft = w[0] == 'f';

		flush(t);
		if (!t->hf) {
			struct para **slot = ft ? &t->d->ftr : &t->d->hdr;

			para_free(*slot);
			*slot = para_new();
			s->dest = ft ? 6 : 5;
			t->hf = *slot;
			s->skip = 0;
			{
				struct para *keep = t->p;

				t->p = t->hf;
				t->hf = keep;	/* (the body's, back at the group's end) */
			}
		}
		return;
	}
	if (W("fldrslt") && t->fldskip) {
		t->fldskip = 0;
		s->skip = 1;
		return;
	}
	if (W("info") || W("pict") || W("footnote") || W("object") ||
	    W("fldinst") || W("themedata") || W("colorschememapping") || W("latentstyles") ||
	    W("datastore") || W("xmlnstbl") || W("listtable") || W("listoverridetable") ||
	    W("rsidtbl") || W("generator") || W("mmathPr") || W("pgdsctbl") || W("revtbl") ||
	    W("headerl") || W("footerl") || W("headerf") || W("footerf") || W("bkmkstart") ||
	    W("bkmkend") || W("shp") || W("nonshppict") || W("pn") || W("filetbl")) {
		s->skip = 1;
		return;
	}
	/* characters */
	if (W("plain")) { int f = t->fmap[0]; memset(r, 0, sizeof(*r)); r->size = 24; r->font = f; return; }
	if (W("b")) { r->flags = has && !v ? r->flags & ~RF_B : r->flags | RF_B; return; }
	if (W("i")) { r->flags = has && !v ? r->flags & ~RF_I : r->flags | RF_I; return; }
	if (W("ul") || W("uld") || W("uldb") || W("ulw") || W("ulth")) {
		r->flags = has && !v ? r->flags & ~RF_U : r->flags | RF_U;
		return;
	}
	if (W("ulnone")) { r->flags &= ~RF_U; return; }
	if (W("strike") || W("striked")) { r->flags = has && !v ? r->flags & ~RF_S : r->flags | RF_S; return; }
	if (W("super")) { r->flags = (r->flags & ~RF_SUB) | RF_SUP; return; }
	if (W("sub")) { r->flags = (r->flags & ~RF_SUP) | RF_SUB; return; }
	if (W("nosupersub")) { r->flags &= ~(RF_SUP | RF_SUB); return; }
	if (W("fs")) { r->size = v > 0 && v < 255 ? v : 24; return; }
	if (W("f")) { r->font = v >= 0 && v < 64 ? t->fmap[v] : 0; return; }
	if (W("cf")) { r->color = v > 0 && v < t->nc ? doc_color(t->d, t->colors[v]) : 0; return; }
	/* paragraphs */
	if (W("pard")) { pard(t); return; }
	if (W("ql")) { a->align = AL_LEFT; return; }
	if (W("qc")) { a->align = AL_CENTER; return; }
	if (W("qr")) { a->align = AL_RIGHT; return; }
	if (W("qj")) { a->align = AL_JUST; return; }
	if (W("li") || W("lin")) { a->li = v / 20; return; }
	if (W("ri") || W("rin")) { a->ri = v / 20; return; }
	if (W("fi")) { a->fi = v / 20; return; }
	if (W("sb")) { a->sb = v / 20 > 255 ? 255 : v < 0 ? 0 : v / 20; return; }
	if (W("sa")) { a->sa = v / 20 > 255 ? 255 : v < 0 ? 0 : v / 20; return; }
	if (W("sl")) { if (v > 0) a->ls = v * 100 / 240 < 100 ? 100 : v * 100 / 240; return; }
	if (W("pagebb")) { a->flags |= PF_PAGEBRK; return; }
	if (W("keepn")) { a->flags |= PF_KEEPNEXT; return; }
	if (W("tx")) { if (a->tabn < 6) a->tab[a->tabn++] = v / 20; return; }
	if (W("s")) {
		int st = v >= 0 && v < 256 ? t->smap[v] : 0;

		a->style = st;
		return;
	}
	if (W("ilvl")) { a->level = v; return; }
	if (W("ls")) { if (!a->list) a->list = LI_BULLET + 0 * v; return; }
	if (W("pnlvlblt")) { a->list = LI_BULLET; return; }
	if (W("pnlvlbody") || W("pndec")) { a->list = LI_NUMBER; return; }
	if (W("paperw")) { t->d->pw = v / 20; return; }
	if (W("paperh")) { t->d->ph = v / 20; return; }
	if (W("margl")) { t->d->ml = v / 20; return; }
	if (W("margr")) { t->d->mr = v / 20; return; }
	if (W("margt")) { t->d->mt = v / 20; return; }
	if (W("margb")) { t->d->mb = v / 20; return; }
	if (W("uc")) { s->uc = v; return; }
	/* text */
	if (W("par")) { new_para(t); return; }
	if (W("sect")) { new_para(t); return; }
	if (W("line")) { putch(t, NW_LB); return; }
	if (W("tab")) { putch(t, '\t'); return; }
	if (W("cell")) { putch(t, '\t'); return; }
	if (W("row")) {			/* (the row's last cell's tab off) */
		if (t->bn && t->buf[t->bn - 1] == '\t')
			t->bn--;
		else if (!t->bn && t->p && t->p->n && t->p->t[t->p->n - 1] == '\t') {
			struct run *lr = &t->p->r[t->p->nr - 1];

			t->p->n--;
			if (lr->len)
				lr->len--;
			para_merge_runs(t->p);
		}
		new_para(t);
		return;
	}
	if (W("page")) {
		new_para(t);
		if (t->p)
			t->p->a.flags |= PF_PAGEBRK, t->pa.flags |= 0;
		return;
	}
	if (W("chpgn")) { putch(t, NW_PGNUM); return; }
	if (W("emdash")) { putch(t, 0x97); return; }
	if (W("endash")) { putch(t, 0x96); return; }
	if (W("bullet")) { putch(t, 0x95); return; }
	if (W("lquote")) { putch(t, 0x91); return; }
	if (W("rquote")) { putch(t, 0x92); return; }
	if (W("ldblquote")) { putch(t, 0x93); return; }
	if (W("rdblquote")) { putch(t, 0x94); return; }
	if (W("emspace") || W("enspace") || W("qmspace")) { putch(t, ' '); return; }
	if (W("u")) {
		int c = cp_from_uni(v < 0 ? v + 65536 : v);

		if (c != -2)
			putch(t, c < 0 ? '?' : c);
		t->skipn = s->uc;
		return;
	}
#undef W
}

struct doc *read_rtf(const u8 *s, unsigned n)
{
	static struct rtf T;		/* (big: off the stack) */
	struct rtf *t = &T;
	const u8 *e = s + n;
	int i, star = 0;

	memset(t, 0, sizeof(*t));
	t->d = doc_new();
	if (!t->d)
		return NULL;
	doc_font(t->d, "Times New Roman", -1);
	for (i = 0; i < 64; i++)
		t->fmap[i] = 0;
	t->ftmp_n = -1;
	t->scur = -1;
	t->st[0].r.size = 24;
	t->st[0].uc = 1;
	pard(t);
	t->p = imp_para(t->d);
	while (t->p && s < e) {
		int c = *s++;

		if (c == '{') {
			flush(t);
			if (t->sp < 47) {
				t->st[t->sp + 1] = t->st[t->sp];
				t->sp++;
			}
			star = 0;
			continue;
		}
		if (c == '}') {
			int dest = t->st[t->sp].dest;

			flush(t);
			if (dest == 1 && t->fnl) {	/* (a font's name without its ;) */
				putch(t, ';');
			}
			if (t->sp > 0)
				t->sp--;
			if ((dest == 5 || dest == 6) && t->st[t->sp].dest != dest) {
				/* the header or footer ended: the body's paragraph back */
				struct para *body = t->hf;

				t->p->a = t->pa;
				t->hf = NULL;
				t->p = body;
			}
			star = 0;
			continue;
		}
		if (c == '\\') {
			if (s >= e)
				break;
			c = *s;
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
				const char *w = (const char *)s;
				int wl, has = 0, v = 0, neg = 0;

				while (s < e && ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')))
					s++;
				wl = (const char *)s - w;
				if (s < e && *s == '-')
					neg = 1, s++;
				while (s < e && *s >= '0' && *s <= '9')
					v = v * 10 + *s++ - '0', has = 1;
				if (neg)
					v = -v;
				if (s < e && *s == ' ')
					s++;
				flush(t);
				if (star) {		/* \*\word: passed over unless known */
					star = 0;
					if (wl == 7 && !memcmp(w, "fldinst", 7)) {
						const u8 *q = s;
						int pg = 0;

						while (q < e && *q != '}' && !pg) {
							if (q + 8 <= e && !memcmp(q, "NUMPAGES", 8))
								pg = NW_PGCNT;
							else if (q + 4 <= e && !memcmp(q, "PAGE", 4))
								pg = NW_PGNUM;
							q++;
						}
						if (pg) {
							t->st[t->sp].skip = 0;
							t->st[t->sp].dest = 0;
							putch(t, pg);
							t->fldskip = 1;
						}
						t->st[t->sp].skip = 1;
						continue;
					}
					if (!(wl == 8 && !memcmp(w, "listtext", 8)) &&
					    !(wl == 2 && !memcmp(w, "pn", 2))) {
						t->st[t->sp].skip = 1;
						continue;
					}
					if (wl == 2) {	/* \*\pn: its kind, read here */
						const u8 *q = s;

						while (q < e && *q != '}') {
							if (q + 9 < e && !memcmp(q, "\\pnlvlblt", 9))
								t->pa.list = LI_BULLET;
							if (q + 6 < e && (!memcmp(q, "\\pndec", 6) || !memcmp(q, "\\pnlvlbo", 8)))
								t->pa.list = LI_NUMBER;
							q++;
						}
						t->st[t->sp].skip = 1;
						continue;
					}
				}
				word(t, w, wl, has, v);
				continue;
			}
			s++;
			switch (c) {
			case '\'': {
				int h = 0, k;

				for (k = 0; k < 2 && s < e; k++, s++)
					h = h * 16 + (*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10);
				putch(t, h);
				break;
			}
			case '*': star = 1; break;
			case '~': putch(t, 0xA0); break;
			case '_': putch(t, '-'); break;
			case '-': break;
			case '\\': case '{': case '}': putch(t, c); break;
			case '\n': case '\r': new_para(t); break;
			case 't': break;
			}
			continue;
		}
		if (c == '\n' || c == '\r')
			continue;
		if (c == '\t') {
			putch(t, '\t');
			continue;
		}
		putch(t, c);
	}
	if (!t->p) {
		doc_free(t->d);
		return NULL;
	}
	flush(t);
	t->p->a = t->pa;
	if (t->d->np > 1 && !t->d->p[t->d->np - 1]->n)
		doc_remove_para(t->d, t->d->np - 1);
	/* the styles' looks, where the text has none of its own */
	for (i = 0; i < t->d->np; i++) {
		struct para *p = t->d->p[i];

		if (p->a.style && !p->a.sb && !p->a.sa) {
			struct pattr a = p->a;

			style_pattr(a.style, &p->a);
			p->a.align = a.align ? a.align : p->a.align;
			p->a.li = a.li, p->a.ri = a.ri, p->a.fi = a.fi;
			p->a.list = a.list, p->a.level = a.level;
			p->a.flags |= a.flags;
			p->a.tabn = a.tabn;
			memcpy(p->a.tab, a.tab, sizeof(a.tab));
		}
		if (!p->a.ls)
			p->a.ls = 100;
	}
	if (nw_oom) {
		doc_free(t->d);
		return NULL;
	}
	imp_finish(t->d);
	return t->d;
}

/* ---- writing ---- */

static void hex(struct buf *o, int c)
{
	static const char h[] = "0123456789abcdef";

	b_puts(o, "\\'");
	b_putc(o, h[c >> 4]);
	b_putc(o, h[c & 15]);
}

static void rtf_text(struct buf *o, const u8 *s, int n)
{
	int i;

	for (i = 0; i < n; i++) {
		int c = s[i];

		if (c == '\\' || c == '{' || c == '}')
			b_putc(o, '\\'), b_putc(o, c);
		else if (c == '\t')
			b_puts(o, "\\tab ");
		else if (c == NW_LB)
			b_puts(o, "\\line ");
		else if (c == NW_PGNUM)
			b_puts(o, "{\\field{\\*\\fldinst PAGE}{\\fldrslt 1}}");
		else if (c == NW_PGCNT)
			b_puts(o, "{\\field{\\*\\fldinst NUMPAGES}{\\fldrslt 1}}");
		else if (c >= 0x80)
			hex(o, c);
		else if (c >= 32)
			b_putc(o, c);
	}
}

static void rtf_runs(struct doc *d, struct buf *o, struct para *p)
{
	int k, st = 0;

	(void)d;
	for (k = 0; k < p->nr; k++) {
		struct run *r = &p->r[k];

		b_puts(o, "{\\f");
		b_num(o, r->font);
		b_puts(o, "\\fs");
		b_num(o, r->size);
		if (r->flags & RF_B) b_puts(o, "\\b");
		if (r->flags & RF_I) b_puts(o, "\\i");
		if (r->flags & RF_U) b_puts(o, "\\ul");
		if (r->flags & RF_S) b_puts(o, "\\strike");
		if (r->flags & RF_SUP) b_puts(o, "\\super");
		if (r->flags & RF_SUB) b_puts(o, "\\sub");
		if (r->color) {
			b_puts(o, "\\cf");
			b_num(o, r->color);
		}
		b_putc(o, ' ');
		rtf_text(o, p->t + st, r->len);
		b_putc(o, '}');
		st += r->len;
	}
}

static void rtf_pattr(struct buf *o, struct pattr *a)
{
	static const char *const q[] = { "\\ql", "\\qc", "\\qr", "\\qj" };
	int i;

	b_puts(o, "\\pard\\plain");
	if (a->style) {
		b_puts(o, "\\s");
		b_num(o, a->style);
	}
	b_puts(o, q[a->align & 3]);
	if (a->li) { b_puts(o, "\\li"); b_num(o, a->li * 20); }
	if (a->ri) { b_puts(o, "\\ri"); b_num(o, a->ri * 20); }
	if (a->fi) { b_puts(o, "\\fi"); b_num(o, a->fi * 20); }
	b_puts(o, "\\sb");
	b_num(o, a->sb * 20);
	b_puts(o, "\\sa");
	b_num(o, a->sa * 20);
	if (a->ls && a->ls != 100) {
		b_puts(o, "\\sl");
		b_num(o, a->ls * 240 / 100);
		b_puts(o, "\\slmult1");
	}
	if (a->flags & PF_PAGEBRK) b_puts(o, "\\pagebb");
	if (a->flags & PF_KEEPNEXT) b_puts(o, "\\keepn");
	for (i = 0; i < a->tabn; i++) {
		b_puts(o, "\\tx");
		b_num(o, a->tab[i] * 20);
	}
	b_putc(o, ' ');
}

int write_rtf(struct doc *d, struct buf *o)
{
	int i;

	b_puts(o, "{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1\n{\\fonttbl");
	for (i = 0; i < d->nf; i++) {
		int fam = fam_of_name(d->fname[i]);

		b_puts(o, "{\\f");
		b_num(o, i);
		b_puts(o, fam == FAM_HELV ? "\\fswiss" : fam == FAM_COUR ? "\\fmodern" : "\\froman");
		b_puts(o, "\\fcharset0 ");
		rtf_text(o, (const u8 *)d->fname[i], strlen(d->fname[i]));
		b_puts(o, ";}");
	}
	b_puts(o, "}\n{\\colortbl;");
	for (i = 1; i < d->ncolor; i++) {
		b_puts(o, "\\red");
		b_num(o, d->color[i] >> 16 & 255);
		b_puts(o, "\\green");
		b_num(o, d->color[i] >> 8 & 255);
		b_puts(o, "\\blue");
		b_num(o, d->color[i] & 255);
		b_putc(o, ';');
	}
	b_puts(o, "}\n{\\stylesheet");
	for (i = 0; i < ST_N; i++) {
		b_puts(o, "{\\s");
		b_num(o, i);
		b_putc(o, ' ');
		b_puts(o, st_name[i]);
		b_puts(o, ";}");
	}
	b_puts(o, "}\n{\\*\\generator NugWrite;}\n");
	b_puts(o, "\\paperw"); b_num(o, d->pw * 20);
	b_puts(o, "\\paperh"); b_num(o, d->ph * 20);
	b_puts(o, "\\margl"); b_num(o, d->ml * 20);
	b_puts(o, "\\margr"); b_num(o, d->mr * 20);
	b_puts(o, "\\margt"); b_num(o, d->mt * 20);
	b_puts(o, "\\margb"); b_num(o, d->mb * 20);
	b_puts(o, "\n");
	if (d->hdr && d->hdr->n) {
		b_puts(o, "{\\header ");
		rtf_pattr(o, &d->hdr->a);
		rtf_runs(d, o, d->hdr);
		b_puts(o, "\\par}\n");
	}
	if (d->ftr && d->ftr->n) {
		b_puts(o, "{\\footer ");
		rtf_pattr(o, &d->ftr->a);
		rtf_runs(d, o, d->ftr);
		b_puts(o, "\\par}\n");
	}
	for (i = 0; i < d->np; i++) {
		struct para *p = d->p[i];

		rtf_pattr(o, &p->a);
		if (p->a.list) {
			u8 lab[8];
			int n = list_label(d, i, lab), li = p->a.li > 0 ? p->a.li : 36 * (p->a.level + 1);

			if (!p->a.li) {
				b_puts(o, "\\li");
				b_num(o, li * 20);
			}
			if (!p->a.fi)
				b_puts(o, "\\fi-360");
			if (p->a.list == LI_BULLET)
				b_puts(o, "{\\*\\pn\\pnlvlblt\\pnf0\\pnindent360{\\pntxtb\\'95}}");
			else
				b_puts(o, "{\\*\\pn\\pnlvlbody\\pndec\\pnstart1\\pnindent360{\\pntxta.}}");
			b_puts(o, "{\\pntext ");
			rtf_text(o, lab, n);
			b_puts(o, "\\tab}");
		}
		rtf_runs(d, o, p);
		b_puts(o, "\\par\n");
	}
	b_puts(o, "}\n");
	return nw_oom ? -1 : 0;
}
