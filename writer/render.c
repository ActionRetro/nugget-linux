/*
 * Drawing the document into a 1-bit picture (1 black, the top bit
 * leftmost): the pages, white on the gray between them, each line's
 * glyphs from the fonts, underlines and strikes, list labels, the
 * selection inverted and the caret. The app sends the rows drawn to its
 * window (nug_bits); the host test writes them to a PBM.
 */
#include "nw.h"

static int cy0 = 0, cy1 = 1 << 30;	/* rows drawn: y0..y1 (draw_doc's; else all) */

void cv_fill(struct canvas *c, int x0, int y0, int x1, int y1, int how)
{
	int y;

	if (x0 < 0) x0 = 0;
	if (y0 < cy0) y0 = cy0;
	if (x1 > c->w) x1 = c->w;
	if (y1 > cy1) y1 = cy1;
	if (y1 > c->h) y1 = c->h;
	if (x0 >= x1 || y0 >= y1)
		return;
	for (y = y0; y < y1; y++) {
		u8 *r = c->bits + y * c->stride;
		int b0 = x0 >> 3, b1 = (x1 - 1) >> 3, b;
		u8 m0 = 0xFF >> (x0 & 7), m1 = 0xFF << (7 - ((x1 - 1) & 7));
		u8 pat = how == 3 ? ((y & 1) ? 0x55 : 0xAA) : 0xFF;

		for (b = b0; b <= b1; b++) {
			u8 m = (b == b0 ? m0 : 0xFF) & (b == b1 ? m1 : 0xFF);

			switch (how) {
			case 0: r[b] &= ~m; break;
			case 1: r[b] |= m; break;
			case 2: r[b] ^= m; break;
			default: r[b] = (r[b] & ~m) | (pat & m); break;
			}
		}
	}
}

static void pix(struct canvas *c, int x, int y)
{
	if (x >= 0 && x < c->w && y >= cy0 && y < cy1 && y < c->h)
		c->bits[y * c->stride + (x >> 3)] |= 0x80 >> (x & 7);
}

int cv_glyph(struct canvas *c, const struct face *f, int x, int y, int ch)
{
	const struct glyph *g;
	const u8 *s;
	int rb, gx, gy, r, sc;

	ch &= 255;
	if (ch < 32 || !f)
		return 0;
	g = &f->g[ch - 32];
	sc = f->scale;
	if (g->off == 0xFFFF || !g->w)
		return g->adv * sc;
	s = f->rows + g->off;
	rb = (g->w + 7) >> 3;
	gx = x + g->xo * sc;
	gy = y + g->yo * sc;
	if (gy >= cy1 || gy >= c->h || gy + g->h * sc <= cy0 || gx >= c->w || gx + g->w * sc <= 0)
		return g->adv * sc;
	if (sc == 1 && gx >= 0 && gx + g->w <= c->w) {
		int sh = gx & 7;

		for (r = 0; r < g->h; r++, s += rb) {
			int yy = gy + r, k;
			u8 *d;

			if (yy < cy0 || yy >= cy1 || yy >= c->h)
				continue;
			d = c->bits + yy * c->stride + (gx >> 3);
			for (k = 0; k < rb; k++) {
				u8 b = s[k];

				d[k] |= b >> sh;
				if (sh && (gx >> 3) + k + 1 < c->stride)
					d[k + 1] |= b << (8 - sh);
			}
		}
	} else {
		for (r = 0; r < g->h; r++, s += rb) {
			int k;

			for (k = 0; k < g->w; k++)
				if (s[k >> 3] & (0x80 >> (k & 7))) {
					int px = gx + k * sc, py = gy + r * sc;

					pix(c, px, py);
					if (sc == 2) {
						pix(c, px + 1, py);
						pix(c, px, py + 1);
						pix(c, px + 1, py + 1);
					}
				}
		}
	}
	return g->adv * sc;
}

void cv_text(struct canvas *c, const struct face *f, int x, int y, const u8 *s, int n)
{
	while (n-- > 0)
		x += cv_glyph(c, f, x, y, *s++);
}

/* ---- the document ---- */

static void draw_line(struct canvas *c, struct doc *d, struct view *v, int pi, int li)
{
	struct para *p = d->p[pi];
	struct line *l = &p->ln[li];
	struct lwalk w;
	int base = l->y + l->asc - v->vy, e = l->e, pg = line_page(d, l->y) + 1;

	/* (spaces at the end: not underlined) */
	while (e > l->s && p->t[e - 1] == ' ')
		e--;
	if (li == 0 && p->a.list) {			/* the label, in the hanging indent */
		u8 lab[8];
		int n = list_label(d, pi, lab), k, x;
		const struct face *f = face_for(d, &p->r[0]);

		if (f) {
			int lw = 0;

			for (k = 0; k < n; k++)
				lw += face_adv(f, lab[k]);
			x = l->x - (p->a.list == LI_BULLET ? 12 : lw + 5) - v->vx;
			if (p->a.align != AL_LEFT) {	/* (centered: just before the text) */
				x = l->x - lw - 5 - v->vx;
			}
			for (k = 0; k < n; k++)
				x += cv_glyph(c, f, x, base, lab[k]);
		}
	}
	lw_start(&w, d, p, l);
	while (w.i < l->e) {
		int ch = p->t[w.i], x = w.x / 16 - v->vx, adv = lw_adv(&w, ch) / 16;
		const struct face *f = w.f;
		int b = base;

		if (w.r->flags & RF_SUP)
			b -= f ? f->asc / 2 + 1 : 4;
		if (w.r->flags & RF_SUB)
			b += f ? f->asc / 3 : 2;
		if (ch == NW_PGNUM || ch == NW_PGCNT) {
			u8 t[6];
			int n = 0, k = ch == NW_PGNUM ? pg : d->npages;

			do
				t[n++] = '0' + k % 10;
			while ((k /= 10) && n < 5);
			while (n)
				x += cv_glyph(c, f, x, b, t[--n]);
		} else if (ch > ' ' && ch != NW_LB) {
			cv_glyph(c, f, x, b, ch);
		}
		if ((w.r->flags & (RF_U | RF_S)) && w.i < e && f) {
			if (w.r->flags & RF_U) {
				int uy = base + 1 + (f->size >= 18);

				cv_fill(c, x, uy, x + adv, uy + 1, 1);
			}
			if (w.r->flags & RF_S) {
				int sy = b - (f->asc * 3 / 10);

				cv_fill(c, x, sy, x + adv, sy + 1, 1);
			}
		}
		lw_step(&w);
	}
}

/* the selection's part on one line: x0..x1 (document), or none */
static int sel_span(struct doc *d, struct view *v, int pi, int li, int *x0, int *x1)
{
	struct para *p = d->p[pi];
	struct line *l = &p->ln[li];
	struct pos a = v->sa, b = v->sb, s, e;
	int last = li == p->nln - 1;

	if (pos_cmp(a, b) > 0) {
		struct pos t = a;

		a = b, b = t;
	}
	if (!pos_cmp(a, b))
		return 0;
	s.p = e.p = pi;
	s.o = l->s;
	e.o = last ? l->e + 1 : l->e;	/* (the paragraph's end: its mark) */
	if (pos_cmp(b, s) <= 0 || pos_cmp(a, e) >= 0)
		return 0;
	*x0 = pos_cmp(a, s) > 0 ? line_x_of(d, p, li, a.o) : l->x;
	if (b.p == pi && (b.o < l->e || (last && b.o == l->e)))
		*x1 = line_x_of(d, p, li, b.o);
	else
		*x1 = l->x + l->w + (last ? 5 : 0);	/* (and the paragraph's mark) */
	return *x1 > *x0;
}

static void draw_page(struct canvas *c, struct doc *d, struct view *v, int pg)
{
	int t = page_top(d, pg) - v->vy, x0 = -v->vx, x1 = d->pw - v->vx;

	cv_fill(c, x0, t, x1, t + d->ph, 0);
	cv_fill(c, x0 - 1, t - 1, x1 + 1, t, 1);
	cv_fill(c, x0 - 1, t + d->ph, x1 + 1, t + d->ph + 1, 1);
	cv_fill(c, x0 - 1, t, x0, t + d->ph, 1);
	cv_fill(c, x1, t, x1 + 1, t + d->ph, 1);
	cv_fill(c, x1 + 1, t + 2, x1 + 3, t + d->ph + 3, 1);	/* (its shadow) */
	cv_fill(c, x0 + 2, t + d->ph + 1, x1 + 3, t + d->ph + 3, 1);
	/* the text area's corners, as LibreOffice marks them */
	{
		int ml = x0 + d->ml, mr = x1 - d->mr, mt = t + d->mt, mb = t + d->ph - d->mb;

		cv_fill(c, ml - 10, mt - 1, ml - 1, mt, 3);
		cv_fill(c, ml - 1, mt - 10, ml, mt - 1, 3);
		cv_fill(c, mr + 1, mt - 1, mr + 10, mt, 3);
		cv_fill(c, mr, mt - 10, mr + 1, mt - 1, 3);
		cv_fill(c, ml - 10, mb, ml - 1, mb + 1, 3);
		cv_fill(c, ml - 1, mb + 1, ml, mb + 10, 3);
		cv_fill(c, mr + 1, mb, mr + 10, mb + 1, 3);
		cv_fill(c, mr, mb + 1, mr + 1, mb + 10, 3);
	}
	/* the header and footer: one line each, in the top and bottom margins */
	{
		int k;

		for (k = 0; k < 2; k++) {
			struct para *hp = k ? d->ftr : d->hdr;
			struct doc tmp;
			struct para *one[1];

			if (!hp || !hp->n)
				continue;
			tmp = *d;
			one[0] = hp;
			tmp.p = one;
			tmp.np = 1;
			if (!hp->laid)
				lay_para(&tmp, 0);
			if (hp->nln) {
				int y = k ? page_top(d, pg) + d->ph - d->mb / 2 - hp->ln[0].h / 2
					  : page_top(d, pg) + d->mt / 2 - hp->ln[0].h / 2;
				int i;

				for (i = 0; i < hp->nln; i++) {
					hp->ln[i].y = y;
					y += hp->ln[i].h;
				}
				tmp.npages = d->npages;
				for (i = 0; i < hp->nln; i++)
					draw_line(c, &tmp, v, 0, i);
			}
		}
	}
}

void draw_doc(struct canvas *c, struct doc *d, struct view *v, int y0, int y1)
{
	int pg, pi, ry0, ry1;

	cy0 = y0 < 0 ? 0 : y0;
	cy1 = y1 > c->h ? c->h : y1;
	if (cy0 >= cy1) {
		cy0 = 0, cy1 = 1 << 30;
		return;
	}
	ry0 = v->vy + cy0, ry1 = v->vy + cy1;
	cv_fill(c, 0, cy0, c->w, cy1, 3);
	for (pg = line_page(d, ry0); pg < d->npages && page_top(d, pg) < ry1 + 4; pg++)
		if (page_top(d, pg) + d->ph + 4 > ry0)
			draw_page(c, d, v, pg);
	pi = para_at_y(d, ry0);
	if (pi > 0)
		pi--;
	for (; pi < d->np; pi++) {
		struct para *p = d->p[pi];
		int li;

		if (p->nln && p->ln[0].y >= ry1)
			break;
		for (li = 0; li < p->nln; li++) {
			struct line *l = &p->ln[li];
			int x0, x1;

			if (l->y >= ry1 || l->y + l->h <= ry0)
				continue;
			draw_line(c, d, v, pi, li);
			if (sel_span(d, v, pi, li, &x0, &x1))
				cv_fill(c, x0 - v->vx, l->y - v->vy, x1 - v->vx, l->y + l->h - v->vy, 2);
		}
	}
	if (v->caret_on && !pos_cmp(v->sa, v->sb)) {
		int x, y, h;

		if (caret_xy(d, v->sa, &x, &y, &h))
			cv_fill(c, x - v->vx, y - v->vy, x - v->vx + 1, y + h - v->vy, 2);
	}
	cy0 = 0, cy1 = 1 << 30;		/* (the others' drawing: not clipped) */
}

int caret_xy(struct doc *d, struct pos at, int *x, int *y, int *h)
{
	struct para *p;
	int l;

	if (at.p < 0 || at.p >= d->np)
		return 0;
	p = d->p[at.p];
	if (!p->nln)
		return 0;
	l = line_of(p, at.o);
	*x = line_x_of(d, p, l, at.o);
	*y = p->ln[l].y;
	*h = p->ln[l].asc + p->ln[l].desc;
	return 1;
}
