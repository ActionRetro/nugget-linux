/*
 * Word 97-2003's .doc, read (and written: doc97w.c).
 *
 * The file is a compound file (OLE2: sectors, a FAT, a directory of
 * streams); the text is in its WordDocument stream, in pieces (the Clx's
 * piece table, in the 0Table or 1Table stream) of 8-bit Windows-1252 or
 * UTF-16. The looks: the characters' by the CHPX pages (bold, italic,
 * underline, strike, super/subscript, size, font, color), the paragraphs'
 * by the PAPX pages (alignment, indents, spacing, page breaks, the list
 * and its level, the style: heading 1-9, Title, Subtitle by the
 * stylesheet's built-in ids). Fields show their results (PAGE a page
 * number). Tables' cells apart at tabs, a row a paragraph. Headers,
 * footnotes and pictures are left out. Word 6 and 95 files: their text.
 */
#include "nw.h"

static unsigned le16(const u8 *p) { return p[0] | p[1] << 8; }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

/* ---- the compound file ---- */

struct cfb {
	const u8 *f;
	unsigned n;
	int shift, mshift;
	u32 *fat;
	unsigned nfat;
	u8 *dir;
	unsigned ndir;
	u8 *mini;		/* the mini stream (the root's) */
	unsigned nmini;
	u32 *mfat;
	unsigned nmfat;
	u32 cutoff;
};

static const u8 *sect(struct cfb *c, u32 s)
{
	unsigned off = (s + 1) << c->shift;

	return off + (1u << c->shift) <= c->n ? c->f + off : NULL;
}

/* a chain of sectors read out: allocated */
static u8 *chain(struct cfb *c, u32 s, unsigned size, unsigned *got)
{
	unsigned ss = 1u << c->shift, k = 0, cap;
	u8 *out;

	cap = size ? size : ss * 64;
	out = nw_alloc(cap + ss);
	if (!out)
		return NULL;
	while (s < 0xFFFFFFFA && k < cap) {
		const u8 *p = sect(c, s);

		if (!p || s >= c->nfat) {
			break;
		}
		if (k + ss > cap) {
			if (size) {
				memcpy(out + k, p, cap - k);
				k = cap;
				break;
			} else {
				u8 *q = nw_realloc(out, cap * 2 + ss);

				if (!q)
					break;
				out = q;
				cap *= 2;
			}
		}
		memcpy(out + k, p, ss);
		k += ss;
		s = c->fat[s];
	}
	*got = k < cap ? k : cap;
	return out;
}

static int cfb_open(struct cfb *c, const u8 *f, unsigned n)
{
	unsigned i, k, nfs, ss;
	u32 difat;

	memset(c, 0, sizeof(*c));
	if (n < 512 || memcmp(f, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8))
		return -1;
	c->f = f, c->n = n;
	c->shift = le16(f + 0x1E);
	c->mshift = le16(f + 0x20);
	if (c->shift < 9 || c->shift > 12 || c->mshift > 8)
		return -1;
	ss = 1u << c->shift;
	nfs = le32(f + 0x2C);
	c->cutoff = le32(f + 0x38);
	if (nfs > n / ss + 1)
		return -1;
	c->nfat = nfs * (ss / 4);
	c->fat = nw_alloc(c->nfat * 4 + 4);
	if (!c->fat)
		return -1;
	/* the FAT's sectors: 109 in the header, the rest in the DIFAT's */
	difat = le32(f + 0x44);
	for (i = 0, k = 0; k < nfs; k++) {
		u32 s;
		const u8 *p;
		unsigned j;

		if (k < 109)
			s = le32(f + 0x4C + k * 4);
		else {
			unsigned idx = k - 109, per = ss / 4 - 1;
			const u8 *d;
			u32 ds = difat;

			while (idx >= per && (d = sect(c, ds))) {
				ds = le32(d + per * 4);
				idx -= per;
			}
			d = sect(c, ds);
			if (!d)
				return -1;
			s = le32(d + idx * 4);
		}
		p = sect(c, s);
		if (!p)
			return -1;
		for (j = 0; j < ss / 4; j++)
			c->fat[i++] = le32(p + j * 4);
	}
	c->dir = chain(c, le32(f + 0x30), 0, &c->ndir);
	if (!c->dir || c->ndir < 128)
		return -1;
	/* the mini stream (the root entry's) and its FAT */
	{
		u32 ms = le32(c->dir + 0x74), msz = le32(c->dir + 0x78);
		unsigned got;

		if (msz && ms < 0xFFFFFFFA)
			c->mini = chain(c, ms, msz, &c->nmini);
		if (le32(f + 0x40)) {
			u8 *m = chain(c, le32(f + 0x3C), le32(f + 0x40) * ss, &got);

			c->mfat = (u32 *)m;
			c->nmfat = got / 4;
			for (i = 0; i < c->nmfat; i++)
				c->mfat[i] = le32(m + i * 4);
		}
	}
	return 0;
}

static void cfb_close(struct cfb *c)
{
	nw_free(c->fat);
	nw_free(c->dir);
	nw_free(c->mini);
	nw_free(c->mfat);
}

/* a stream by its name: allocated */
static u8 *cfb_get(struct cfb *c, const char *name, unsigned *len)
{
	unsigned i, nl = strlen(name);

	for (i = 0; i + 128 <= c->ndir; i += 128) {
		const u8 *e = c->dir + i;
		unsigned l = le16(e + 0x40), k;

		if (e[0x42] != 2 || l != (nl + 1) * 2)
			continue;
		for (k = 0; k < nl; k++)
			if (le16(e + k * 2) != (u8)name[k])
				break;
		if (k < nl)
			continue;
		{
			u32 s = le32(e + 0x74), size = le32(e + 0x78);
			unsigned got;

			if (size < c->cutoff && c->mini) {	/* from the mini stream */
				unsigned ms = 1u << c->mshift, o = 0;
				u8 *out = nw_alloc(size + 1);

				if (!out)
					return NULL;
				while (s < 0xFFFFFFFA && o < size && s < c->nmfat) {
					unsigned off = s << c->mshift, take = size - o < ms ? size - o : ms;

					if (off + take > c->nmini)
						break;
					memcpy(out + o, c->mini + off, take);
					o += take;
					s = c->mfat[s];
				}
				*len = o;
				return out;
			}
			{
				u8 *out = chain(c, s, size, &got);

				*len = got;
				return out;
			}
		}
	}
	return NULL;
}

/* ---- Word's own ---- */

struct fkpe { u32 fc0, fc1; const u8 *g; int gl; int istd; };

struct w97 {
	struct doc *d;
	const u8 *w, *t;		/* WordDocument, the table */
	unsigned wn, tn;
	struct fkpe *chp, *pap;
	int nchp, npap;
	u8 sti[512];			/* istd -> our style (0xFF: unknown) */
	int nstd;
	int fmap[256];			/* ftc -> the document's font */
	int nfont;
	/* lists: an LFO's (1-based) LST's levels that are bullets */
	u16 lfobul[64];
	int nlfo;
};

static int sprm_len(const u8 *g, int left)
{
	unsigned s = le16(g);

	switch (s >> 13) {
	case 0: case 1: return 3;
	case 2: case 4: case 5: return 4;
	case 3: return 6;
	case 7: return 5;
	default:
		if (s == 0xD608 && left >= 4)
			return 2 + 2 + le16(g + 2) - 1 + 1;
		if (left >= 3)
			return 3 + g[2];
		return left;
	}
}

static void read_fkps(struct w97 *z, unsigned fc, unsigned lcb, int pap, struct fkpe **out, int *nout)
{
	unsigned n, i;
	struct fkpe *e;
	int ne = 0, cap = 64;

	*out = NULL;
	*nout = 0;
	if (!lcb || fc + lcb > z->tn || lcb < 12)
		return;
	n = (lcb - 4) / 8;
	e = nw_alloc(cap * sizeof(*e));
	if (!e)
		return;
	for (i = 0; i < n; i++) {
		u32 pn = le32(z->t + fc + (n + 1) * 4 + i * 4) & 0x3FFFFF;
		const u8 *pg = z->w + pn * 512;
		int cnt, k;

		if (pn * 512 + 512 > z->wn)
			continue;
		cnt = pg[511];
		for (k = 0; k < cnt; k++) {
			unsigned b;

			if (ne == cap) {
				struct fkpe *q = nw_realloc(e, cap * 2 * sizeof(*e));

				if (!q)
					break;
				e = q;
				cap *= 2;
			}
			e[ne].fc0 = le32(pg + k * 4);
			e[ne].fc1 = le32(pg + k * 4 + 4);
			e[ne].g = NULL;
			e[ne].gl = 0;
			e[ne].istd = 0;
			if (pap) {
				b = pg[(cnt + 1) * 4 + k * 13] * 2;
				if (b && b < 511) {
					int cb = pg[b], len;
					const u8 *p = pg + b + 1;

					if (!cb) {
						cb = pg[b + 1];
						p++;
						len = cb * 2;
					} else
						len = cb * 2 - 1;
					if (p + len <= pg + 511 && len >= 2) {
						e[ne].istd = le16(p);
						e[ne].g = p + 2;
						e[ne].gl = len - 2;
					}
				}
			} else {
				b = pg[(cnt + 1) * 4 + k] * 2;
				if (b && b < 511 && b + 1 + pg[b] <= 511) {
					e[ne].g = pg + b + 1;
					e[ne].gl = pg[b];
				}
			}
			ne++;
		}
	}
	*out = e;
	*nout = ne;
}

static const struct fkpe *find_fc(const struct fkpe *e, int n, u32 fc, int *hint)
{
	int lo = 0, hi = n - 1;

	if (*hint >= 0 && *hint < n && e[*hint].fc0 <= fc && fc < e[*hint].fc1)
		return &e[*hint];
	while (lo <= hi) {
		int m = (lo + hi) / 2;

		if (fc < e[m].fc0)
			hi = m - 1;
		else if (fc >= e[m].fc1)
			lo = m + 1;
		else {
			*hint = m;
			return &e[m];
		}
	}
	return NULL;
}

static const u32 ico_rgb[17] = { 0, 0x000000, 0x0000FF, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000,
	0xFFFF00, 0xFFFFFF, 0x000080, 0x008080, 0x008000, 0x800080, 0x800000, 0x808000,
	0x808080, 0xC0C0C0 };

static void apply_chp(struct w97 *z, struct run *r, const u8 *g, int gl, const struct run *base)
{
	int i = 0;

	while (i + 2 <= gl) {
		unsigned s = le16(g + i);
		int l = sprm_len(g + i, gl - i);
		const u8 *op = g + i + 2;
		int fl = 0;

		if (l <= 0 || i + l > gl)
			break;
		switch (s) {
		case 0x0835: fl = RF_B; break;
		case 0x0836: fl = RF_I; break;
		case 0x0837: case 0x2A53: fl = RF_S; break;
		case 0x2A3E:
			r->flags = op[0] ? r->flags | RF_U : r->flags & ~RF_U;
			break;
		case 0x4A43: if (le16(op) > 1 && le16(op) < 255) r->size = le16(op); break;
		case 0x4A4F: case 0x4A3D:
			if (le16(op) < 256)
				r->font = z->fmap[le16(op)];
			break;
		case 0x2A48:
			r->flags &= ~(RF_SUP | RF_SUB);
			r->flags |= op[0] == 1 ? RF_SUP : op[0] == 2 ? RF_SUB : 0;
			break;
		case 0x2A42:
			r->color = op[0] && op[0] < 17 ? doc_color(z->d, ico_rgb[op[0]]) : 0;
			break;
		case 0x6870:
			if (!(op[3] & 0xFF))
				r->color = doc_color(z->d, (u32)op[0] << 16 | op[1] << 8 | op[2]);
			break;
		}
		if (fl) {	/* (0 off, 1 on, 0x80 the style's, 0x81 not the style's) */
			int v = op[0];

			if (v == 0x80)
				v = base->flags & fl ? 1 : 0;
			else if (v == 0x81)
				v = base->flags & fl ? 0 : 1;
			r->flags = v ? r->flags | fl : r->flags & ~fl;
		}
		i += l;
	}
}

static void apply_pap(struct w97 *z, struct pattr *a, const u8 *g, int gl)
{
	int i = 0;

	while (i + 2 <= gl) {
		unsigned s = le16(g + i);
		int l = sprm_len(g + i, gl - i);
		const u8 *op = g + i + 2;

		if (l <= 0 || i + l > gl)
			break;
		switch (s) {
		case 0x2403: case 0x2461:
			a->align = op[0] == 1 ? AL_CENTER : op[0] == 2 ? AL_RIGHT : op[0] >= 3 ? AL_JUST : AL_LEFT;
			break;
		case 0x840F: case 0x845E: a->li = (s16)le16(op) / 20; break;
		case 0x840E: case 0x845D: a->ri = (s16)le16(op) / 20; break;
		case 0x8411: case 0x8460: a->fi = (s16)le16(op) / 20; break;
		case 0xA413: { int v = le16(op) / 20; a->sb = v > 255 ? 255 : v; break; }
		case 0xA414: { int v = le16(op) / 20; a->sa = v > 255 ? 255 : v; break; }
		case 0x6412:
			if (le16(op + 2) && (s16)le16(op) > 0)
				a->ls = (s16)le16(op) * 100 / 240;
			break;
		case 0x2407: if (op[0]) a->flags |= PF_PAGEBRK; else a->flags &= ~PF_PAGEBRK; break;
		case 0x2405: if (op[0]) a->flags |= PF_KEEPNEXT; else a->flags &= ~PF_KEEPNEXT; break;
		case 0x260A: a->level = op[0] < 9 ? op[0] : 8; break;
		case 0x460B: {
			int lfo = le16(op);

			if (lfo > 0 && lfo < 0xF800)
				a->list = lfo <= z->nlfo && !(z->lfobul[lfo - 1] >> a->level & 1) ? LI_NUMBER : LI_BULLET,
				a->tabn = (u8)lfo;	/* (its LFO: the level's kind, at the end) */
			else
				a->list = 0;
			break;
		}
		}
		i += l;
	}
}

static int sti_style(int sti)
{
	if (sti == 1) return ST_H1;
	if (sti == 2) return ST_H2;
	if (sti >= 3 && sti <= 9) return ST_H3;
	if (sti == 62) return ST_TITLE;
	if (sti == 74) return ST_SUBTITLE;
	return ST_NORMAL;
}

static void read_stsh(struct w97 *z, unsigned fc, unsigned lcb)
{
	unsigned cb, i, o, cstd, base;

	memset(z->sti, 0xFF, sizeof(z->sti));
	if (!lcb || fc + lcb > z->tn || lcb < 4)
		return;
	cb = le16(z->t + fc);
	if (cb < 4)
		return;
	cstd = le16(z->t + fc + 2);
	base = le16(z->t + fc + 4);
	o = fc + 2 + cb;
	for (i = 0; i < cstd && i < 512 && o + 2 <= fc + lcb; i++) {
		unsigned l = le16(z->t + o);

		if (l >= 2) {
			unsigned sti = le16(z->t + o + 2) & 0xFFF;

			z->sti[i] = sti_style(sti);
			if (sti >= 0xFFE && l > base + 2) {	/* (a style of the user's: by name) */
				unsigned nm = o + 2 + base, cch = le16(z->t + nm), k;
				char n[24];

				for (k = 0; k < cch && k < 23 && nm + 4 + k * 2 <= o + 2 + l; k++)
					n[k] = z->t[nm + 2 + k * 2];
				n[k] = 0;
				if (!nw_strncasecmp(n, "quot", 4) || !nw_strncasecmp(n, "block", 5))
					z->sti[i] = ST_QUOTE;
				else if (!nw_strncasecmp(n, "code", 4) || !nw_strncasecmp(n, "html pre", 8))
					z->sti[i] = ST_CODE;
			}
		}
		o += 2 + l;
	}
	z->nstd = i;
	/* the default font (the stylesheet's ftcAsci): font 0's first */
	if (cb >= 14)
		z->fmap[0] = z->fmap[le16(z->t + fc + 2 + 12) & 255];
}

static void read_fonts(struct w97 *z, unsigned fc, unsigned lcb)
{
	unsigned n, o, i;

	if (!lcb || fc + lcb > z->tn || lcb < 4)
		return;
	n = le16(z->t + fc);
	o = fc + 4;
	if (n == 0xFFFF)		/* (extended: counts in 16 bits after) */
		return;
	for (i = 0; i < n && i < 256 && o < fc + lcb; i++) {
		unsigned cb = z->t[o] + 1, k;
		char name[32];

		if (o + cb > fc + lcb)
			break;
		for (k = 0; k < 31 && 40 + k * 2 + 1 < cb; k++) {
			unsigned u = le16(z->t + o + 40 + k * 2);

			if (!u)
				break;
			name[k] = u < 128 ? u : '?';
		}
		name[k] = 0;
		z->fmap[i] = doc_font(z->d, name[0] ? name : "Times New Roman", -1);
		o += cb;
	}
	z->nfont = i;
}

static void read_lists(struct w97 *z)
{
	unsigned fl = le32(z->w + 0x02E2), ll = le32(z->w + 0x02E6);
	unsigned ff = le32(z->w + 0x02EA), lf = le32(z->w + 0x02EE);
	static s32 lsid[64];
	static u16 bul[64];
	int nlst, i, k;
	unsigned o;

	if (z->wn < 0x02F2 || !ll || fl + ll > z->tn || !lf || ff + lf > z->tn)
		return;
	nlst = (s16)le16(z->t + fl);
	if (nlst <= 0 || nlst > 64)
		return;
	o = fl + 2 + nlst * 28;			/* (the LVLs after the PlfLst, past its lcb) */
	for (i = 0; i < nlst; i++) {
		const u8 *f = z->t + fl + 2 + i * 28;
		int nlvl = f[26] & 1 ? 1 : 9;

		lsid[i] = le32(f);
		bul[i] = 0;
		for (k = 0; k < nlvl && o + 28 <= z->tn; k++) {
			const u8 *v = z->t + o;
			unsigned cch;

			if (v[4] == 0x17)		/* (nfc 23: a bullet) */
				bul[i] |= 1 << k;
			o += 28 + v[25] + v[24];	/* (its PAPX and CHPX) */
			if (o + 2 > z->tn)
				break;
			cch = le16(z->t + o);
			o += 2 + cch * 2;
		}
		if (nlvl == 1 && (bul[i] & 1))
			bul[i] = 0x1FF;
	}
	z->nlfo = le32(z->t + ff);
	if (z->nlfo > 64)
		z->nlfo = 64;
	for (i = 0; i < z->nlfo; i++) {
		s32 id = le32(z->t + ff + 4 + i * 16);

		z->lfobul[i] = 0;
		for (k = 0; k < nlst; k++)
			if (lsid[k] == id)
				z->lfobul[i] = bul[k];
	}
}

struct doc *read_doc(const u8 *f, unsigned n, const char **err)
{
	static struct w97 Z;
	struct w97 *z = &Z;
	struct cfb c;
	u8 *wd = NULL, *tb = NULL;
	unsigned wn = 0, tn = 0, flags, nfib;
	int ccp, i;
	struct doc *d = NULL;

	memset(z, 0, sizeof(*z));
	if (cfb_open(&c, f, n)) {
		*err = "It isn't a Word 97-2003 document (its compound file can't be read).";
		cfb_close(&c);
		return NULL;
	}
	wd = cfb_get(&c, "WordDocument", &wn);
	if (!wd || wn < 0x200 || le16(wd) != 0xA5EC) {
		*err = "It isn't a Word document (no WordDocument stream in it).";
		goto out;
	}
	flags = le16(wd + 0x0A);
	nfib = le16(wd + 2);
	if (flags & 0x0100) {
		*err = "It's encrypted (password-protected), which NugWrite can't open.";
		goto out;
	}
	d = doc_new();
	if (!d)
		goto out;
	z->d = d;
	z->w = wd, z->wn = wn;
	if (nfib < 101) {		/* Word 6 and 95: their text, at fcMin..fcMac */
		u32 a = le32(wd + 0x18), b = le32(wd + 0x1C);
		struct doc *t;

		if (a < b && b <= wn) {
			t = read_txt(wd + a, b - a);
			doc_free(d);
			d = t;
		}
		goto out;
	}
	tb = cfb_get(&c, flags & 0x0200 ? "1Table" : "0Table", &tn);
	if (!tb) {
		*err = "Its table stream is missing.";
		doc_free(d);
		d = NULL;
		goto out;
	}
	z->t = tb, z->tn = tn;
	for (i = 0; i < 256; i++)
		z->fmap[i] = 0;
	doc_font(d, "Times New Roman", -1);
	read_fonts(z, le32(wd + 0x0112), le32(wd + 0x0116));
	read_stsh(z, le32(wd + 0x00A2), le32(wd + 0x00A6));
	/* (the default font: the document's first, for Normal) */
	if (z->fmap[0] && z->fmap[0] < d->nf) {
		char tmp[32];
		int f0 = z->fmap[0], k;

		memcpy(tmp, d->fname[0], 32);
		memcpy(d->fname[0], d->fname[f0], 32);
		memcpy(d->fname[f0], tmp, 32);
		for (k = 0; k < 256; k++)
			z->fmap[k] = z->fmap[k] == f0 ? 0 : z->fmap[k] == 0 ? f0 : z->fmap[k];
	}
	read_fkps(z, le32(wd + 0x00FA), le32(wd + 0x00FE), 0, &z->chp, &z->nchp);
	read_fkps(z, le32(wd + 0x0102), le32(wd + 0x0106), 1, &z->pap, &z->npap);
	read_lists(z);
	ccp = le32(wd + 0x4C);
	{
		u32 fclx = le32(wd + 0x01A2), lclx = le32(wd + 0x01A6), o, e, lcb;
		int np, pi, cp = 0, hc = -1, hp = -1, fld[8], fd = 0, skip = 0;
		struct para *p;
		struct pattr cur;
		struct run r;
		int last_chp = -2, last_st = -1;

		if (fclx + lclx > tn || !lclx) {
			*err = "Its piece table is missing.";
			doc_free(d);
			d = NULL;
			goto out;
		}
		o = fclx;
		e = fclx + lclx;
		while (o < e && tb[o] == 1)
			o += 3 + le16(tb + o + 1);
		if (o + 5 > e || tb[o] != 2) {
			*err = "Its piece table can't be read.";
			doc_free(d);
			d = NULL;
			goto out;
		}
		lcb = le32(tb + o + 1);
		o += 5;
		np = (lcb - 4) / 12;
		p = imp_para(d);
		memset(&cur, 0, sizeof(cur));
		cur.ls = 100;
		style_run(ST_NORMAL, &r, d);
		for (pi = 0; pi < np && p && cp < ccp; pi++) {
			u32 c0 = le32(tb + o + pi * 4), c1 = le32(tb + o + (pi + 1) * 4);
			u32 fcv = le32(tb + o + (np + 1) * 4 + pi * 8 + 2);
			int comp = (fcv & 0x40000000) != 0;
			u32 fc = comp ? (fcv & 0x3FFFFFFF) / 2 : fcv;
			u32 k;
			u8 buf[128];
			int bn = 0;

			for (k = c0; k < c1 && (int)k < ccp && p; k++, cp++) {
				u32 at = fc + (k - c0) * (comp ? 1 : 2);
				unsigned u;
				int ch, lastc;

				if (at + (comp ? 1 : 2) > wn)
					break;
				u = comp ? wd[at] : le16(wd + at);
				/* the paragraph's looks (from its PAPX), the run's */
				{
					const struct fkpe *pe = find_fc(z->pap, z->npap, at, &hp);
					const struct fkpe *ce = find_fc(z->chp, z->nchp, at, &hc);
					int st = pe && pe->istd < 512 && z->sti[pe->istd] != 0xFF ?
						 z->sti[pe->istd] : ST_NORMAL;
					int ci = ce ? (int)(ce - z->chp) : -1;

					if (pe && (pe - z->pap) != last_st) {
						memset(&cur, 0, sizeof(cur));
						style_pattr(st, &cur);
						cur.sa = 0, cur.ls = 100;	/* (Word 97's Normal) */
						if (st >= ST_H1 && st <= ST_H3)
							cur.sb = 12, cur.sa = 3;
						apply_pap(z, &cur, pe->g, pe->gl);
						if (cur.list && cur.tabn) {
							int lfo = cur.tabn;

							cur.list = lfo <= z->nlfo && !(z->lfobul[lfo - 1] >> cur.level & 1) ?
								   LI_NUMBER : LI_BULLET;
							cur.tabn = 0;
						}
						last_st = pe - z->pap;
						last_chp = -2;
					}
					if (ci != last_chp) {
						struct run base;

						if (bn) {
							para_append(p, buf, bn, &r);
							bn = 0;
						}
						style_run(cur.style, &base, d);
						r = base;
						if (ce)
							apply_chp(z, &r, ce->g, ce->gl, &base);
						last_chp = ci;
					}
				}
				/* fields: the instruction passed over, PAGE a number */
				if (u == 0x13) {
					if (fd < 8)
						fld[fd] = 1;
					fd++;
					continue;
				}
				if (u == 0x14 && fd) {
					if (fd <= 8 && fld[fd - 1] >= 2) {
						buf[bn++] = fld[fd - 1] == 2 ? NW_PGNUM : NW_PGCNT;
						fld[fd - 1] = 3;
					} else if (fd <= 8)
						fld[fd - 1] = 0;
					continue;
				}
				if (u == 0x15 && fd) {
					fd--;
					continue;
				}
				if (fd && fd <= 8 && fld[fd - 1]) {	/* (instruction or a PAGE's result) */
					if (fld[fd - 1] == 1 && (u == 'P' || u == 'N')) {
						/* (its word: PAGE or NUMPAGES) */
						u32 q = at;
						char w[9];
						int m;

						for (m = 0; m < 8 && q + (comp ? 1 : 2) <= wn; m++, q += comp ? 1 : 2)
							w[m] = comp ? wd[q] : wd[q];
						w[8] = 0;
						if (!memcmp(w, "NUMPAGES", 8))
							fld[fd - 1] = 4;
						else if (!memcmp(w, "PAGE", 4) && (w[4] == ' ' || w[4] == '\\' || w[4] == 0x14))
							fld[fd - 1] = 2;
					}
					continue;
				}
				(void)skip;
				lastc = bn ? buf[bn - 1] : p->n ? p->t[p->n - 1] : 0;
				if (u == 0x0D || u == 0x0C || (u == 0x07 && lastc == '\t')) {
					if (u == 0x07 && bn)
						bn--;		/* (a row's end: its last tab off) */
					else if (u == 0x07)
						lastc = -1;
					if (bn)
						para_append(p, buf, bn, &r), bn = 0;
					if (lastc == -1) {
						/* (a row's end: its last tab off) */
						p->n--;
						para_merge_runs(p);
						if (!para_runs_ok(p) && p->r[p->nr - 1].len)
							p->r[p->nr - 1].len--;
						para_merge_runs(p);
					}
					p->a = cur;
					p->r[0].font = p->n ? p->r[0].font : r.font;
					if (!p->n) {
						p->r[0] = r;
						p->r[0].len = 0;
					}
					p = imp_para(d);
					if (p && u == 0x0C)
						p->a.flags |= PF_PAGEBRK;
					if (p) {
						p->r[0] = r;
						p->r[0].len = 0;
					}
					continue;
				}
				switch (u) {
				case 0x07: ch = '\t'; break;
				case 0x09: ch = '\t'; break;
				case 0x0B: ch = NW_LB; break;
				case 0x1E: ch = '-'; break;
				case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x08: case 0x1F:
					ch = -2; break;
				default:
					ch = u < 32 ? -2 : comp ? (int)u : cp_from_uni(u);
				}
				if (ch == -2)
					continue;
				buf[bn++] = ch < 0 ? '?' : ch;
				if (bn == sizeof(buf))
					para_append(p, buf, bn, &r), bn = 0;
			}
			if (p && bn)
				para_append(p, buf, bn, &r);
		}
		if (p) {
			p->a = cur;
			if (d->np > 1 && !p->n)
				doc_remove_para(d, d->np - 1);
		}
	}
out:
	nw_free(wd);
	nw_free(tb);
	nw_free(z->chp);
	nw_free(z->pap);
	cfb_close(&c);
	if (d && nw_oom) {
		doc_free(d);
		d = NULL;
	}
	if (d)
		imp_finish(d);
	return d;
}
