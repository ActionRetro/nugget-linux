/*
 * The fonts: the build's faces (mkfonts.py's nwfonts.h, deflated), each
 * inflated the first time it's drawn or measured, and kept. A run's font
 * is found by its name (Times New Roman, Calibri, Courier New and the
 * rest go to the family nearest), its size the nearest the build has
 * (past the biggest by half, a face of half the size drawn doubled).
 */
#include "nw.h"
#include "nwfonts.h"		/* (made by mkfonts.py at build time) */

const char *const *fam_name = nw_fam_names;
int fam_n = NW_NFAM;
unsigned fam_have;

const char *fam_real(int fam)
{
	static const char *const real[4] = { "Times New Roman", "Arial", "Courier New",
		"Century Schoolbook" };

	return fam < 4 ? real[fam] : fam_name[fam];
}

static struct face cache[NW_NFACES * 2];	/* (each face plain and doubled) */
static u8 tried[NW_NFACES];

static int has(const char *n, const char *const *k)
{
	int i, l = strlen(n);

	for (; *k; k++)
		for (i = 0; i + (int)strlen(*k) <= l; i++)
			if (!nw_strncasecmp(n + i, *k, strlen(*k)))
				return 1;
	return 0;
}

int fam_of_name(const char *n)
{
	static const char *const mono[] = { "cour", "mono", "consol", "typewriter", "menlo",
		"monaco", "lucida console", "fixed", "source code", "code pro", "fira code", NULL };
	static const char *const sans[] = { "arial", "helv", "calibri", "sans", "verdana",
		"tahoma", "segoe", "aptos", "trebuchet", "geneva", "chicago", "gill", "futura",
		"franklin", "lucida grande", "roboto", "open sans", "carlito", "inter", "frutiger",
		"univers", "myriad", "noto sans", "dejavu sans", "liberation sans", "avenir", NULL };
	static const char *const ncen[] = { "century", "schoolbook", "bookman", "palatino",
		"book antiqua", "georgia", "cambria", "caladea", "new york", "baskerville",
		"constantia", "charter", NULL };
	int i, want;

	if (!fam_have)
		for (i = 0; i < NW_NFACES; i++)
			fam_have |= 1u << nw_zfaces[i].fam;
	/* one of the build's own by its name ("Lora", "PT Serif Caption") */
	for (i = 4; i < fam_n; i++) {
		int l = strlen(fam_name[i]);

		if ((fam_have & (1u << i)) && !nw_strncasecmp(n, fam_name[i], l) && (!n[l] || n[l] == ' '))
			return i;
	}
	want = has(n, mono) ? FAM_COUR : has(n, sans) ? FAM_HELV : has(n, ncen) ? FAM_NCEN : FAM_TIMES;
	if (fam_have & (1u << want))
		return want;
	if (want == FAM_COUR)
		return FAM_TIMES;
	return want == FAM_NCEN || fam_have & 1 ? FAM_TIMES : FAM_HELV;
}

static const struct face *load(int i, int scale)
{
	struct face *f = &cache[i * 2 + (scale == 2)];
	const struct nwface_z *z = &nw_zfaces[i];

	if (f->g)
		return f;
	if (!cache[i * 2].g) {
		u8 *raw;

		if (tried[i])
			return NULL;
		tried[i] = 1;
		raw = nw_alloc(z->raw);
		if (!raw)
			return NULL;
		if (nw_inflate(z->z, z->zlen, raw, z->raw) != (int)z->raw) {
			nw_free(raw);
			return NULL;
		}
		/* (its 7-byte entries made glyphs: the offset big-endian, in place) */
		{
			struct glyph *g = nw_alloc(224 * sizeof(*g));
			int c;

			if (!g) {
				nw_free(raw);
				return NULL;
			}
			for (c = 0; c < 224; c++) {
				const u8 *e = raw + c * 7;

				g[c].off = e[0] << 8 | e[1];
				g[c].adv = e[2];
				g[c].xo = (s8)e[3];
				g[c].yo = (s8)e[4];
				g[c].w = e[5];
				g[c].h = e[6];
			}
			cache[i * 2].g = g;
			cache[i * 2].rows = raw + 224 * 7;
		}
		cache[i * 2].fam = z->fam;
		cache[i * 2].style = z->style;
		cache[i * 2].size = z->size;
		cache[i * 2].asc = z->asc;
		cache[i * 2].desc = z->desc;
		cache[i * 2].scale = 1;
	}
	if (scale == 2) {
		*f = cache[i * 2];
		f->scale = 2;
		f->size *= 2;
		f->asc *= 2;
		f->desc *= 2;
	}
	return f;
}

static const struct face *face_get1(int fam, int style, int px);

/* (the last few asked for, kept: a line's runs ask again and again) */
const struct face *face_get(int fam, int style, int px)
{
	static struct { short key; const struct face *f; } c[8];
	static int next;
	short key = (short)(fam << 12 | style << 8 | (px & 255));
	int i;

	for (i = 0; i < 8; i++)
		if (c[i].f && c[i].key == key)
			return c[i].f;
	{
		const struct face *f = face_get1(fam, style, px);	/* (it may ask itself) */

		c[next].key = key;
		c[next].f = f;
		next = (next + 1) & 7;
		return f;
	}
}

static const struct face *face_get1(int fam, int style, int px)
{
	int i, best = -1, bd = 1000, big = 0;

	for (i = 0; i < NW_NFACES; i++)
		if (nw_zfaces[i].fam == fam && nw_zfaces[i].style == style && nw_zfaces[i].size > big)
			big = nw_zfaces[i].size;
	if (!big) {			/* (no such family or style: the first's) */
		if (style)
			return face_get(fam, 0, px);
		if (fam != nw_zfaces[0].fam)
			return face_get(nw_zfaces[0].fam, 0, px);
		return NULL;
	}
	if (px > big + big / 2) {	/* doubled */
		const struct face *f = face_get(fam, style, (px + 1) / 2);

		if (f && f->scale == 1) {
			for (i = 0; i < NW_NFACES; i++)
				if (cache[i * 2].g == f->g)
					return load(i, 2);
		}
		return f;
	}
	for (i = 0; i < NW_NFACES; i++)
		if (nw_zfaces[i].fam == fam && nw_zfaces[i].style == style) {
			int dd = nw_zfaces[i].size - px;

			if (dd < 0)
				dd = -dd * 5 / 4;	/* (between two: the bigger) */
			if (dd < bd)
				bd = dd, best = i;
		}
	return best >= 0 ? load(best, 1) : NULL;
}

const struct face *face_for(struct doc *d, const struct run *r)
{
	int fam = FAM_TIMES;

	if (r->font < d->nf) {
		if (!d->ffam[r->font])
			d->ffam[r->font] = 1 + fam_of_name(d->fname[r->font]);
		fam = d->ffam[r->font] - 1;
	}
	int px = (r->size + 1) / 2;
	int st = (r->flags & RF_B ? 1 : 0) | (r->flags & RF_I ? 2 : 0);

	if (r->flags & (RF_SUP | RF_SUB))
		px = px * 2 / 3;
	if (px < 6)
		px = 6;
	return face_get(fam, st, px);
}

int face_adv(const struct face *f, int c)
{
	c &= 255;
	if (c < 32)
		return 0;
	return f->g[c - 32].adv * f->scale;
}
