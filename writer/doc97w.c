/*
 * Word 97-2003's .doc, written: a compound file (512-byte sectors, no
 * mini stream: both streams padded past 4 KB) of two streams --
 * WordDocument (the FIB, the text a byte a character, the CHPX and PAPX
 * pages, the section's page size and margins) and 1Table (the stylesheet,
 * the fonts, the bin tables, the piece table, the section table, the
 * lists, the Dop). Every run's and paragraph's looks are written as its
 * own (the styles carry names only: Normal, Heading 1-3, Title,
 * Subtitle, Quote, Code). Headers and footers aren't written yet.
 */
#include "nw.h"

static void p16(u8 *p, unsigned v) { p[0] = v, p[1] = v >> 8; }
static void p32(u8 *p, u32 v) { p16(p, v & 0xffff); p16(p + 2, v >> 16); }
static void w16(struct buf *b, unsigned v) { b_putc(b, v); b_putc(b, v >> 8); }
static void w32(struct buf *b, u32 v) { w16(b, v & 0xffff); w16(b, v >> 16); }
static void pad(struct buf *b, unsigned to)
{
	while (b->n % to)
		b_putc(b, 0);
}

/* ---- the looks, as sprms ---- */

static int chpx(struct doc *d, const struct run *r, u8 *g)
{
	int n = 0;

	p16(g + n, 0x4A4F), p16(g + n + 2, r->font), n += 4;		/* the font */
	p16(g + n, 0x4A51), p16(g + n + 2, r->font), n += 4;		/* (its others) */
	p16(g + n, 0x4A43), p16(g + n + 2, r->size), n += 4;		/* size */
	p16(g + n, 0x0835), g[n + 2] = !!(r->flags & RF_B), n += 3;
	p16(g + n, 0x0836), g[n + 2] = !!(r->flags & RF_I), n += 3;
	if (r->flags & RF_U)
		p16(g + n, 0x2A3E), g[n + 2] = 1, n += 3;
	if (r->flags & RF_S)
		p16(g + n, 0x0837), g[n + 2] = 1, n += 3;
	if (r->flags & (RF_SUP | RF_SUB))
		p16(g + n, 0x2A48), g[n + 2] = r->flags & RF_SUP ? 1 : 2, n += 3;
	if (r->color && r->color < d->ncolor) {
		u32 c = d->color[r->color];

		p16(g + n, 0x6870);
		g[n + 2] = c >> 16, g[n + 3] = c >> 8, g[n + 4] = c, g[n + 5] = 0;
		n += 6;
	}
	return n;
}

static int papx(struct para *p, u8 *g)	/* (the istd first) */
{
	static const u8 sti_istd[ST_N] = { 0, 15, 16, 1, 2, 3, 17, 18 };
	struct pattr *a = &p->a;
	int n = 0, li = a->li, fi = a->fi;

	p16(g, sti_istd[a->style < ST_N ? a->style : 0]), n = 2;
	if (a->list) {
		if (li <= 0)
			li = 36 * (a->level + 1);
		if (fi >= 0)
			fi = -18;
	}
	p16(g + n, 0x2403), g[n + 2] = a->align, n += 3;
	p16(g + n, 0x2461), g[n + 2] = a->align, n += 3;
	p16(g + n, 0x840F), p16(g + n + 2, li * 20), n += 4;
	p16(g + n, 0x840E), p16(g + n + 2, a->ri * 20), n += 4;
	p16(g + n, 0x8411), p16(g + n + 2, fi * 20), n += 4;
	p16(g + n, 0xA413), p16(g + n + 2, a->sb * 20), n += 4;
	p16(g + n, 0xA414), p16(g + n + 2, a->sa * 20), n += 4;
	p16(g + n, 0x6412), p16(g + n + 2, (a->ls ? a->ls : 100) * 240 / 100), p16(g + n + 4, 1), n += 6;
	if (a->flags & PF_PAGEBRK)
		p16(g + n, 0x2407), g[n + 2] = 1, n += 3;
	if (a->flags & PF_KEEPNEXT)
		p16(g + n, 0x2405), g[n + 2] = 1, n += 3;
	if (a->list) {
		p16(g + n, 0x460B), p16(g + n + 2, a->list == LI_BULLET ? 1 : 2), n += 4;
		p16(g + n, 0x260A), g[n + 2] = a->level, n += 3;
	}
	if (a->tabn) {			/* sprmPChgTabsPapx: the stops added */
		int i;

		p16(g + n, 0xC60D);
		g[n + 2] = 1 + 1 + a->tabn * 3;
		g[n + 3] = 0;		/* (none deleted) */
		g[n + 4] = a->tabn;
		n += 5;
		for (i = 0; i < a->tabn; i++)
			p16(g + n, a->tab[i] * 20), n += 2;
		for (i = 0; i < a->tabn; i++)
			g[n++] = 0;	/* (left, no leader) */
	}
	return n;
}

/* ---- formatted pages (FKPs) ---- */

#define NBTE 512
struct fkp {
	struct buf *w;		/* WordDocument */
	u8 pg[512];
	int n, top;		/* entries; where the props start */
	int pap;
	u32 fc0;
	u32 bfc[NBTE], bpn[NBTE];	/* each page's first fc, its number */
	int npages;
	u32 lastfc;
};

static void fkp_init(struct fkp *f, struct buf *w, int pap)
{
	memset(f, 0, sizeof(*f));
	f->w = w;
	f->pap = pap;
	f->top = 511;
}

static void fkp_flush(struct fkp *f)
{
	if (!f->n || f->npages == NBTE)
		return;
	f->pg[511] = f->n;
	pad(f->w, 512);
	f->bfc[f->npages] = f->fc0;
	f->bpn[f->npages] = f->w->n / 512;
	b_put(f->w, f->pg, 512);
	f->npages++;
	memset(f->pg, 0, 512);
	f->n = 0;
	f->top = 511;
}

/* the entry for fc0..fc1 with these props (g, gl: the grpprl) */
static void fkp_add(struct fkp *f, u32 fc0, u32 fc1, const u8 *g, int gl)
{
	int esz = f->pap ? 13 : 1, need, off;

	for (;;) {
		int fcs = (f->n + 2) * 4, ents = (f->n + 1) * esz;

		need = f->pap ? (gl & 1 ? gl + 1 : gl + 2) : gl + 1;
		off = (f->top - need) & ~1;
		if (fcs + ents <= off)
			break;
		fkp_flush(f);
	}
	if (!f->n)
		f->fc0 = fc0;
	/* (the fcs array grows by one: the entries after it move up) */
	memmove(f->pg + (f->n + 2) * 4, f->pg + (f->n + 1) * 4, f->n * esz);
	p32(f->pg + f->n * 4, fc0);
	p32(f->pg + (f->n + 1) * 4, fc1);
	{
		u8 *e = f->pg + (f->n + 2) * 4 + f->n * esz, *q = f->pg + off;

		memset(e, 0, esz);
		e[0] = off / 2;
		if (f->pap) {
			if (gl & 1) {
				q[0] = (gl + 1) / 2;
				memcpy(q + 1, g, gl);
			} else {
				q[0] = 0;
				q[1] = gl / 2;
				memcpy(q + 2, g, gl);
			}
		} else {
			q[0] = gl;
			memcpy(q + 1, g, gl);
		}
	}
	f->top = off;
	f->n++;
	f->lastfc = fc1;
}

static void bte_out(struct fkp *f, struct buf *t, u32 *fc, u32 *lcb)
{
	int i;

	*fc = t->n;
	for (i = 0; i < f->npages; i++)
		w32(t, f->bfc[i]);
	w32(t, f->lastfc);
	for (i = 0; i < f->npages; i++)
		w32(t, f->bpn[i]);
	*lcb = t->n - *fc;
}

/* ---- the stylesheet ---- */

static void std_entry(struct buf *t, int sti, int para, const char *name, int based)
{
	struct buf s = { 0 };
	int i, n = strlen(name);

	w16(&s, sti & 0xFFF);				/* sti, flags */
	w16(&s, (para ? 1 : 2) | (based & 0xFFF) << 4);	/* stk, istdBase */
	w16(&s, (para ? 2 : 1) | 0 << 4);		/* cupx, istdNext (Normal) */
	w16(&s, 0);					/* bchUpe */
	w16(&s, 0);					/* grfstd */
	w16(&s, n);
	for (i = 0; i < n; i++)
		w16(&s, (u8)name[i]);
	w16(&s, 0);
	pad(&s, 2);
	if (para) {
		w16(&s, 2);			/* UPX PAPX: the istd alone */
		w16(&s, 0);
	}
	w16(&s, 0);				/* UPX CHPX: none */
	w16(t, s.n);
	b_put(t, s.p, s.n);
	b_free(&s);
}

static void stsh(struct buf *t)
{
	static const struct { int istd, sti; const char *n; int para; } st[] = {
		{ 0, 0, "Normal", 1 }, { 1, 1, "heading 1", 1 }, { 2, 2, "heading 2", 1 },
		{ 3, 3, "heading 3", 1 }, { 10, 65, "Default Paragraph Font", 0 },
		{ 15, 62, "Title", 1 }, { 16, 74, "Subtitle", 1 }, { 17, 0xFFE, "Quote", 1 },
		{ 18, 0xFFE, "Code", 1 },
	};
	int istd, k = 0;

	w16(t, 18);			/* cbStshi */
	w16(t, 19);			/* cstd */
	w16(t, 10);			/* cbSTDBaseInFile */
	w16(t, 1);			/* fStdStylenamesWritten */
	w16(t, 0x5B);			/* stiMaxWhenSaved */
	w16(t, 15);			/* istdMaxFixedWhenSaved */
	w16(t, 0);			/* nVerBuiltInNamesWhenSaved */
	w16(t, 0); w16(t, 0); w16(t, 0);	/* the default fonts: 0 */
	for (istd = 0; istd < 19; istd++) {
		if (k < (int)(sizeof(st) / sizeof(st[0])) && st[k].istd == istd) {
			std_entry(t, st[k].sti, st[k].para, st[k].n, istd ? 0 : 0xFFF);
			k++;
		} else
			w16(t, 0);	/* (an empty slot) */
	}
}

static void ffn_table(struct doc *d, struct buf *t)
{
	int i, k;

	w16(t, d->nf);
	w16(t, 0);
	for (i = 0; i < d->nf; i++) {
		int n = strlen(d->fname[i]), fam = fam_of_name(d->fname[i]);
		int sz = 39 + (n + 1) * 2;

		b_putc(t, sz);		/* cbFfnM1: its size less one */
		b_putc(t, (fam == FAM_HELV ? 2 : fam == FAM_COUR ? 3 : 1) << 4 | 4 | (fam == FAM_COUR ? 1 : 2));
		w16(t, 400);
		b_putc(t, 0);		/* chs: ANSI */
		b_putc(t, 0);
		for (k = 0; k < 10 + 24; k++)
			b_putc(t, 0);	/* panose, fs */
		for (k = 0; k < n; k++)
			w16(t, (u8)d->fname[i][k]);
		w16(t, 0);
	}
}

/* the lists: a bullet one and a numbered one, nine levels each */
static void lists(struct buf *t, u32 *fl, u32 *ll, u32 *ff, u32 *lf)
{
	int l, k;

	*fl = t->n;
	w16(t, 2);
	for (l = 0; l < 2; l++) {
		w32(t, 0x4E570001 + l);		/* lsid */
		w32(t, 0);			/* tplc */
		for (k = 0; k < 9; k++)
			w16(t, 0x0FFF);
		b_putc(t, 0);			/* (nine levels) */
		b_putc(t, 0);
	}
	*ll = t->n - *fl;
	/* the LVLs, after the PlfLst */
	for (l = 0; l < 2; l++)
		for (k = 0; k < 9; k++) {
			static const u8 nfc[3] = { 0, 4, 2 };	/* 1. a. i. */
			static const u16 bul[3] = { 0x2022, 'o', 0x2013 };
			u8 g[8];

			w32(t, 1);			/* iStartAt */
			b_putc(t, l ? nfc[k % 3] : 0x17);
			b_putc(t, 0);			/* jc left */
			b_putc(t, l ? 1 : 0);		/* rgbxchNums: the placeholder's place */
			for (int j = 1; j < 9; j++)
				b_putc(t, 0);
			b_putc(t, 0);			/* ixchFollow: a tab */
			w32(t, 0);
			w32(t, 0);
			b_putc(t, 0);			/* cbGrpprlChpx */
			b_putc(t, 8);			/* cbGrpprlPapx */
			b_putc(t, 0);
			b_putc(t, 0);
			p16(g, 0x840F), p16(g + 2, 720 * (k + 1));
			p16(g + 4, 0x8411), p16(g + 6, (u16)-360);
			b_put(t, g, 8);
			if (l) {
				w16(t, 2);		/* "%k." */
				w16(t, k);
				w16(t, '.');
			} else {
				w16(t, 1);
				w16(t, bul[k % 3]);
			}
		}
	*ff = t->n;
	w32(t, 2);
	for (l = 0; l < 2; l++) {
		w32(t, 0x4E570001 + l);
		w32(t, 0);
		w32(t, 0);
		b_putc(t, 0), b_putc(t, 0), b_putc(t, 0), b_putc(t, 0);
	}
	for (l = 0; l < 2; l++)
		w32(t, 0xFFFFFFFF);		/* (LFOData: no overrides) */
	*lf = t->n - *ff;
}

/* ---- the compound file ---- */

static void dirent(struct buf *o, const char *name, int type, u32 left, u32 right, u32 child,
		   u32 start, u32 size)
{
	int i, n = strlen(name);

	for (i = 0; i < 32; i++)
		w16(o, i < n ? (u8)name[i] : 0);
	w16(o, n ? (n + 1) * 2 : 0);
	b_putc(o, type);
	b_putc(o, 1);				/* black */
	w32(o, left);
	w32(o, right);
	w32(o, child);
	for (i = 0; i < 16 + 4 + 16; i++)
		b_putc(o, 0);
	w32(o, start);
	w32(o, size);
	w32(o, 0);
}

static void cfb_write(struct buf *o, struct buf *wd, struct buf *tb)
{
	u32 ws = (wd->n + 511) / 512, ts = (tb->n + 511) / 512, nfat = 1, total, i, s;

	for (;;) {			/* (the FAT's own sectors counted in) */
		total = nfat + 1 + ws + ts;
		if ((total + 127) / 128 <= nfat)
			break;
		nfat++;
	}
	if (nfat > 109)
		return;			/* (a document of 7 MB and more: not here) */
	/* the header */
	b_put(o, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8);
	for (i = 0; i < 16; i++)
		b_putc(o, 0);
	w16(o, 0x3E); w16(o, 3); w16(o, 0xFFFE); w16(o, 9); w16(o, 6);
	for (i = 0; i < 6; i++)
		b_putc(o, 0);
	w32(o, 0);			/* directory sectors (v3: 0) */
	w32(o, nfat);
	w32(o, nfat);			/* the directory: after the FAT */
	w32(o, 0);
	w32(o, 4096);
	w32(o, 0xFFFFFFFE); w32(o, 0);	/* no mini FAT */
	w32(o, 0xFFFFFFFE); w32(o, 0);	/* no DIFAT */
	for (i = 0; i < 109; i++)
		w32(o, i < nfat ? i : 0xFFFFFFFF);
	/* the FAT */
	for (s = 0; s < nfat * 128; s++) {
		u32 v = 0xFFFFFFFF;

		if (s < nfat)
			v = 0xFFFFFFFD;
		else if (s == nfat)
			v = 0xFFFFFFFE;		/* the directory: one sector */
		else if (s < nfat + 1 + ws)
			v = s + 1 < nfat + 1 + ws ? s + 1 : 0xFFFFFFFE;
		else if (s < total)
			v = s + 1 < total ? s + 1 : 0xFFFFFFFE;
		w32(o, v);
	}
	/* the directory: the root, WordDocument, 1Table (left of it), one unused */
	dirent(o, "Root Entry", 5, 0xFFFFFFFF, 0xFFFFFFFF, 1, 0xFFFFFFFE, 0);
	dirent(o, "WordDocument", 2, 2, 0xFFFFFFFF, 0xFFFFFFFF, nfat + 1, wd->n);
	dirent(o, "1Table", 2, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, nfat + 1 + ws, tb->n);
	dirent(o, "", 0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0);
	b_put(o, wd->p, wd->n);
	pad(o, 512);
	b_put(o, tb->p, tb->n);
	pad(o, 512);
}

/* ---- the document ---- */

int write_doc(struct doc *d, struct buf *out)
{
	static struct fkp C, P;
	struct buf wd = { 0 }, tb = { 0 };
	u32 ccp = 0, fct = 1024, fc, i;
	u32 f_stsh, l_stsh, f_chp, l_chp, f_pap, l_pap, f_clx, l_clx, f_ffn, l_ffn, f_sed, l_sed;
	u32 f_dop, l_dop, f_lst, l_lst, f_lfo, l_lfo, sepx;
	u8 g[96];
	int pi;

	/* the FIB's room, then the text from 1024 */
	for (i = 0; i < 1024; i++)
		b_putc(&wd, 0);
	for (pi = 0; pi < d->np; pi++) {
		struct para *p = d->p[pi];
		int k;

		for (k = 0; k < p->n; k++) {
			int c = p->t[k];

			b_putc(&wd, c == NW_LB ? 0x0B : c == NW_PGNUM || c == NW_PGCNT ? '#' : c);
		}
		b_putc(&wd, 0x0D);
		ccp += p->n + 1;
	}
	fkp_init(&C, &wd, 0);
	fkp_init(&P, &wd, 1);
	/* the runs' looks: CHPX pages (the paragraph's mark: its last run's) */
	fc = fct;
	for (pi = 0; pi < d->np; pi++) {
		struct para *p = d->p[pi];
		int k;

		for (k = 0; k < p->nr; k++) {
			int n = p->r[k].len + (k == p->nr - 1);	/* (with the mark) */

			if (!n)
				continue;
			fkp_add(&C, fc, fc + n, g, chpx(d, &p->r[k], g));
			fc += n;
		}
	}
	fkp_flush(&C);
	fc = fct;
	for (pi = 0; pi < d->np; pi++) {
		struct para *p = d->p[pi];

		fkp_add(&P, fc, fc + p->n + 1, g, papx(p, g));
		fc += p->n + 1;
	}
	fkp_flush(&P);
	/* the section's: the page's size and margins */
	sepx = wd.n;
	{
		u8 s[32];
		int n = 0;

		p16(s + n, 0xB01F), p16(s + n + 2, d->pw * 20), n += 4;
		p16(s + n, 0xB020), p16(s + n + 2, d->ph * 20), n += 4;
		p16(s + n, 0xB021), p16(s + n + 2, d->ml * 20), n += 4;
		p16(s + n, 0xB022), p16(s + n + 2, d->mr * 20), n += 4;
		p16(s + n, 0x9023), p16(s + n + 2, d->mt * 20), n += 4;
		p16(s + n, 0x9024), p16(s + n + 2, d->mb * 20), n += 4;
		w16(&wd, n);
		b_put(&wd, s, n);
	}
	while (wd.n < 4096 + 512)
		b_putc(&wd, 0);		/* (past the mini stream's cutoff) */

	/* 1Table */
	f_stsh = tb.n;
	stsh(&tb);
	l_stsh = tb.n - f_stsh;
	pad(&tb, 2);
	bte_out(&C, &tb, &f_chp, &l_chp);
	bte_out(&P, &tb, &f_pap, &l_pap);
	f_ffn = tb.n;
	ffn_table(d, &tb);
	l_ffn = tb.n - f_ffn;
	f_clx = tb.n;
	b_putc(&tb, 2);
	w32(&tb, 4 * 2 + 8);
	w32(&tb, 0);
	w32(&tb, ccp);
	w16(&tb, 0);
	w32(&tb, (fct * 2) | 0x40000000);	/* (8-bit text) */
	w16(&tb, 0);
	l_clx = tb.n - f_clx;
	f_sed = tb.n;
	w32(&tb, 0);
	w32(&tb, ccp);
	w16(&tb, 0);
	w32(&tb, sepx);
	w16(&tb, 0);
	w32(&tb, 0xFFFFFFFF);
	l_sed = tb.n - f_sed;
	lists(&tb, &f_lst, &l_lst, &f_lfo, &l_lfo);
	f_dop = tb.n;
	{
		u8 dop[544];

		memset(dop, 0, sizeof(dop));
		p16(dop + 10, 720);		/* dxaTab: half an inch */
		b_put(&tb, dop, sizeof(dop));
	}
	l_dop = tb.n - f_dop;
	while (tb.n < 4096 + 512)
		b_putc(&tb, 0);

	/* the FIB */
	{
		u8 *f = wd.p;
		u8 *lc = f + 0x9A;

		p16(f, 0xA5EC);
		p16(f + 2, 0x00C1);
		p16(f + 6, 0x0409);
		p16(f + 0x0A, 0x0200 | 0x1000);		/* 1Table, extended chars */
		p16(f + 0x0C, 0x00BF);
		p16(f + 0x20, 14);			/* csw */
		p16(f + 0x3E, 22);			/* cslw */
		p32(f + 0x40, wd.n);			/* cbMac */
		p32(f + 0x4C, ccp);			/* ccpText */
		p16(f + 0x98, 0x5D);			/* cbRgFcLcb */
#define FL(i, fc, lcb) (p32(lc + (i) * 8, fc), p32(lc + (i) * 8 + 4, lcb))
		FL(0, f_stsh, l_stsh);
		FL(1, f_stsh, l_stsh);
		FL(6, f_sed, l_sed);
		FL(12, f_chp, l_chp);
		FL(13, f_pap, l_pap);
		FL(15, f_ffn, l_ffn);
		FL(31, f_dop, l_dop);
		FL(33, f_clx, l_clx);
		FL(73, f_lst, l_lst);
		FL(74, f_lfo, l_lfo);
#undef FL
		p16(f + 0x9A + 93 * 8, 0);		/* cswNew */
	}
	memset(out, 0, sizeof(*out));
	cfb_write(out, &wd, &tb);
	b_free(&wd);
	b_free(&tb);
	return nw_oom || !out->n ? -1 : 0;
}
