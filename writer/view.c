/*
 * NugWrite's window: the toolbar (style, font and size pop-ups; bold,
 * italic, underline; the four alignments; bullets, numbers; indents),
 * the ruler (the page's inches, its margins, the paragraph's indents,
 * dragged), the page view, the scroll bar and the status line (the page,
 * the words). Each part is drawn into a picture of its own here and sent
 * whole (nug_bits): nothing flashes as it changes. The page view's
 * picture is kept: an edit draws again only the rows it changed, a
 * scroll moves the rest (nug_scroll) and draws what came into sight.
 */
#include "app.h"

static struct canvas TBC, RUC, STC, SBC;	/* toolbar, ruler, status, scroll bar */
static int dy0 = 1 << 30, dy1 = -1;		/* the page view's rows to draw (the document's) */
int sb_held;
int words_n, words_dirty = 1;

static int cv_new(struct canvas *c, int w, int h)
{
	nw_free(c->bits);
	c->w = w > 0 ? w : 1;
	c->h = h > 0 ? h : 1;
	c->stride = (c->w + 15) / 16 * 2;
	c->bits = nw_zalloc(c->stride * c->h);
	return c->bits ? 0 : -1;
}

int view_quiet;		/* (drawn, not sent: the window's first expose sends it) */

static void cv_send(struct canvas *c, int x, int y, int r0, int r1)
{
	if (view_quiet)
		return;
	if (r0 < 0)
		r0 = 0;
	if (r1 > c->h)
		r1 = c->h;
	if (r0 >= r1)
		return;
	nug_bits_stride(win, x, y + r0, c->w, r1 - r0,
			(const unsigned short *)(c->bits + r0 * c->stride), c->stride / 2, NUG_COPY);
}

/* the chrome's own text: Helvetica, from our fonts */
static const struct face *ui_face(int bold, int px)
{
	return face_get(fam_have & (1u << FAM_HELV) ? FAM_HELV : FAM_TIMES, bold ? 1 : 0, px);
}

static int text_w(const struct face *f, const char *s)
{
	int w = 0;

	while (*s)
		w += face_adv(f, (u8)*s++);
	return w;
}

static void cv_str(struct canvas *c, const struct face *f, int x, int y, const char *s)
{
	cv_text(c, f, x, y, (const u8 *)s, strlen(s));
}

static void cv_frame(struct canvas *c, int x0, int y0, int x1, int y1)
{
	cv_fill(c, x0, y0, x1, y0 + 1, 1);
	cv_fill(c, x0, y1 - 1, x1, y1, 1);
	cv_fill(c, x0, y0, x0 + 1, y1, 1);
	cv_fill(c, x1 - 1, y0, x1, y1, 1);
}

void view_init(void)
{
	memset(&V, 0, sizeof(V));
	V.caret_on = 1;
	V.zoom = 100;
}

static void place_x(void)
{
	if (D->pw + 16 <= vw)
		V.vx = -(vw - D->pw) / 2;
	else {
		V.vx = D->ml - 10;		/* (the text's column in sight) */
		if (V.vx + vw > D->pw + 8)
			V.vx = D->pw + 8 - vw;
		if (V.vx < -8)
			V.vx = -8;
	}
}

int view_resize(void)
{
	vw = W - SB_W;
	vh = H - VIEW_Y - ST_H;
	if (vw < 32)
		vw = 32;
	if (vh < 16)
		vh = 16;
	if (cv_new(&CV, vw, vh) || cv_new(&TBC, W, TB_H) || cv_new(&RUC, vw, RU_H) ||
	    cv_new(&STC, W, ST_H) || cv_new(&SBC, SB_W, vh + 1))
		return -1;
	place_x();
	return 0;
}

void view_mark(int y0, int y1)
{
	if (y0 < dy0)
		dy0 = y0;
	if (y1 > dy1)
		dy1 = y1;
}

void view_mark_para(int p0, int p1, int to_end)
{
	struct para *a, *b;

	if (p0 < 0)
		p0 = 0;
	if (p1 >= D->np)
		p1 = D->np - 1;
	a = D->p[p0];
	b = D->p[p1];
	if (!a->nln || !b->nln)
		return;
	view_mark(a->ln[0].y - a->a.sb - 2, to_end ? V.vy + vh + 1 :
		  b->ln[b->nln - 1].y + b->ln[b->nln - 1].h + 2);
}

void view_flush(void)
{
	int y0 = dy0, y1 = dy1;

	dy0 = 1 << 30, dy1 = -1;
	if (y1 <= y0)
		return;
	y0 -= V.vy, y1 -= V.vy;
	if (y0 < 0)
		y0 = 0;
	if (y1 > vh)
		y1 = vh;
	if (y0 >= y1)
		return;
	draw_doc(&CV, D, &V, y0, y1);
	cv_send(&CV, 0, VIEW_Y, y0, y1);
}

void view_rows(int y0, int y1)
{
	view_mark(y0, y1);
	view_flush();
}

void view_all(void)
{
	lay_doc(D);
	draw_doc(&CV, D, &V, 0, vh);
	cv_send(&CV, 0, VIEW_Y, 0, vh);
	dy0 = 1 << 30, dy1 = -1;
}

static int max_vy(void)
{
	int m = doc_height(D) - vh;

	return m > 0 ? m : 0;
}

void view_scroll_to(int ny)
{
	int dy;

	if (ny > max_vy())
		ny = max_vy();
	if (ny < 0)
		ny = 0;
	dy = ny - V.vy;
	if (!dy)
		return;
	view_flush();			/* (what's pending, where it is now) */
	V.vy = ny;
	if (dy > 0 && dy < vh) {
		memmove(CV.bits, CV.bits + dy * CV.stride, (vh - dy) * CV.stride);
		nug_scroll(win, 0, VIEW_Y, vw, VIEW_Y + vh, 0, -dy);
		view_mark(ny + vh - dy, ny + vh);
	} else if (dy < 0 && -dy < vh) {
		memmove(CV.bits - dy * CV.stride, CV.bits, (vh + dy) * CV.stride);
		nug_scroll(win, 0, VIEW_Y, vw, VIEW_Y + vh, 0, -dy);
		view_mark(ny, ny - dy);
	} else
		view_mark(ny, ny + vh);
	view_flush();
	draw_scrollbar();
	pointer_areas();
}

void view_caret_shown(void)
{
	int x, y, h, ny = V.vy, nx = V.vx;

	lay_doc(D);
	if (!caret_xy(D, V.sb, &x, &y, &h))
		return;
	if (y < V.vy + 4)
		ny = y - vh / 3;
	else if (y + h > V.vy + vh - 4)
		ny = y + h - vh + vh / 3;
	if (x < V.vx + 4)
		nx = x - vw / 4;
	else if (x > V.vx + vw - 6)
		nx = x - vw * 3 / 4;
	if (nx != V.vx) {
		V.vx = nx;
		V.vy = ny < 0 ? 0 : ny > max_vy() ? max_vy() : ny;
		view_all();
		draw_ruler();
		draw_scrollbar();
		return;
	}
	if (ny != V.vy)
		view_scroll_to(ny);
}

/* ---- the toolbar ---- */

enum { T_STYLE, T_FONT, T_SIZE, T_B, T_I, T_U, T_AL, T_AC, T_AR, T_AJ, T_BUL, T_NUM, T_OUT, T_IN, T_N };
static short tbx[T_N][2];

static const char *const size_names[] = { "8", "9", "10", "11", "12", "14", "16", "18", "20", "24",
	"28", "36", "48", "72" };
#define NSIZES 14

/* the looks at the caret, or the selection's start */
struct run *cur_look(void)
{
	struct pos a = V.sa, b = V.sb;

	if (!has_sel() && typing_set)
		return &typing;
	sel_order(&a, &b);
	if (has_sel() && a.o == D->p[a.p]->n && a.p < b.p)
		a.p++, a.o = 0;
	return run_at(D->p[a.p], has_sel() ? a.o + 1 : a.o);
}

static void tb_button(int k, int x, int w, int on)
{
	tbx[k][0] = x;
	tbx[k][1] = x + w;
	cv_frame(&TBC, x, 3, x + w, TB_H - 3);
	if (on)
		cv_fill(&TBC, x + 1, 4, x + w - 1, TB_H - 4, 2);
}

static void tb_popup(int k, int x, int w, const char *label)
{
	const struct face *f = ui_face(0, 10);
	int l = strlen(label);
	char t[40];

	tbx[k][0] = x;
	tbx[k][1] = x + w;
	cv_frame(&TBC, x, 3, x + w, TB_H - 3);
	cv_fill(&TBC, x + 2, TB_H - 3, x + w + 1, TB_H - 2, 1);	/* (its shadow) */
	cv_fill(&TBC, x + w, 5, x + w + 1, TB_H - 2, 1);
	memcpy(t, label, l < 39 ? l + 1 : 39);
	t[39] = 0;
	while (l > 0 && text_w(f, t) > w - 16)
		t[--l] = 0;
	cv_str(&TBC, f, x + 4, 14, t);
	/* the triangle */
	{
		int tx = x + w - 10, i;

		for (i = 0; i < 4; i++)
			cv_fill(&TBC, tx + i, 9 + i, tx + 7 - i, 10 + i, 1);
	}
}

static void lines_icon(int x, int al)
{
	static const u8 len[5] = { 12, 8, 12, 6, 10 };
	int i;

	for (i = 0; i < 5; i++) {
		int l = al == AL_JUST ? 12 : len[i], x0 = x;

		if (al == AL_CENTER)
			x0 = x + (12 - l) / 2;
		else if (al == AL_RIGHT)
			x0 = x + 12 - l;
		cv_fill(&TBC, x0, 6 + i * 2, x0 + l, 7 + i * 2, 1);
	}
}

void draw_toolbar(void)
{
	struct run *r = cur_look();
	struct para *p = D->p[V.sb.p];
	const struct face *f;
	int x = 4, bw = 18, k;
	char sz[8];

	memset(TBC.bits, 0, TBC.stride * TBC.h);
	cv_fill(&TBC, 0, TB_H - 1, W, TB_H, 1);
	tb_popup(T_STYLE, x, W < 600 ? 80 : 96, st_name[p->a.style]);
	x += (W < 600 ? 80 : 96) + 6;
	tb_popup(T_FONT, x, W < 600 ? 76 : 100,
		 r->font < D->nf ? fam_name[fam_of_name(D->fname[r->font])] : "Times");
	x += (W < 600 ? 76 : 100) + 6;
	k = r->size / 2;
	sz[0] = 0;
	{
		char *s = sz;

		if (k >= 10)
			*s++ = '0' + k / 10;
		*s++ = '0' + k % 10;
		if (r->size & 1)
			*s++ = '.', *s++ = '5';
		*s = 0;
	}
	tb_popup(T_SIZE, x, 34, sz);
	x += 34 + 8;
	tb_button(T_B, x, bw, 0);
	f = face_get(FAM_TIMES, 1, 12);
	cv_glyph(&TBC, f, x + 5, 15, 'B');
	if (r->flags & RF_B)
		cv_fill(&TBC, x + 1, 4, x + bw - 1, TB_H - 4, 2);
	x += bw - 1;
	tb_button(T_I, x, bw, 0);
	f = face_get(FAM_TIMES, 2, 12);
	cv_glyph(&TBC, f, x + 6, 15, 'I');
	if (r->flags & RF_I)
		cv_fill(&TBC, x + 1, 4, x + bw - 1, TB_H - 4, 2);
	x += bw - 1;
	tb_button(T_U, x, bw, 0);
	f = face_get(FAM_TIMES, 0, 12);
	cv_glyph(&TBC, f, x + 5, 14, 'U');
	cv_fill(&TBC, x + 4, 16, x + 14, 17, 1);
	if (r->flags & RF_U)
		cv_fill(&TBC, x + 1, 4, x + bw - 1, TB_H - 4, 2);
	x += bw + 7;
	for (k = 0; k < 4; k++) {
		tb_button(T_AL + k, x, bw, 0);
		lines_icon(x + 3, k);
		if (p->a.align == k)
			cv_fill(&TBC, x + 1, 4, x + bw - 1, TB_H - 4, 2);
		x += bw - 1;
	}
	x += 8;
	if (x + 4 * bw < W) {
		int i;

		tb_button(T_BUL, x, bw, 0);
		for (i = 0; i < 3; i++) {
			cv_fill(&TBC, x + 3, 7 + i * 3, x + 5, 9 + i * 3, 1);
			cv_fill(&TBC, x + 7, 7 + i * 3, x + 15, 8 + i * 3, 1);
		}
		if (p->a.list == LI_BULLET)
			cv_fill(&TBC, x + 1, 4, x + bw - 1, TB_H - 4, 2);
		x += bw - 1;
		tb_button(T_NUM, x, bw, 0);
		f = face_get(FAM_HELV, 0, 8);
		for (i = 0; i < 3; i++) {
			cv_glyph(&TBC, f, x + 2, 10 + i * 3 + (i == 2), '1' + i);
			cv_fill(&TBC, x + 7, 7 + i * 3, x + 15, 8 + i * 3, 1);
		}
		if (p->a.list == LI_NUMBER)
			cv_fill(&TBC, x + 1, 4, x + bw - 1, TB_H - 4, 2);
		x += bw + 7;
		for (k = 0; k < 2; k++) {	/* decrease, increase the indent */
			tb_button(T_OUT + k, x, bw, 0);
			for (i = 0; i < 4; i++)
				cv_fill(&TBC, x + 8, 6 + i * 3, x + 15, 7 + i * 3, 1);
			for (i = 0; i < 3; i++)
				if (k)
					cv_fill(&TBC, x + 3 + i, 8 + i, x + 4 + i, 14 - i, 1);
				else
					cv_fill(&TBC, x + 5 - i, 8 + i, x + 6 - i, 14 - i, 1);
			x += bw - 1;
		}
	} else
		tbx[T_BUL][1] = tbx[T_NUM][1] = tbx[T_OUT][1] = tbx[T_IN][1] = -1;
	cv_send(&TBC, 0, 0, 0, TB_H);
}

int toolbar_click(int x, int y)
{
	int k;

	if (y >= TB_H)
		return 0;
	for (k = 0; k < T_N; k++)
		if (x >= tbx[k][0] && x < tbx[k][1])
			break;
	switch (k) {
	case T_STYLE: {
		int c = popup(tbx[k][0], TB_H - 2, 110, st_name, ST_N, D->p[V.sb.p]->a.style);

		if (c >= 0)
			apply_style(c);
		break;
	}
	case T_FONT: {
		const char *names[32];
		int fams[32], n = 0, i, cur = 0, c;
		struct run *r = cur_look();

		for (i = 0; i < fam_n && n < 32; i++)
			if (fam_have & (1u << i)) {
				if (r->font < D->nf && fam_of_name(D->fname[r->font]) == i)
					cur = n;
				fams[n] = i;
				names[n++] = fam_name[i];
			}
		c = popup(tbx[k][0], TB_H - 2, 130, names, n, cur);
		if (c >= 0) {

			apply_char(CA_FONT, 0, doc_font(D, fam_real(fams[c]), -1));
		}
		break;
	}
	case T_SIZE: {
		int c, i, cur = 4;
		struct run *r = cur_look();

		for (i = 0; i < NSIZES; i++)
			if (nw_atoi(size_names[i], -1) * 2 == r->size)
				cur = i;
		c = popup(tbx[k][0], TB_H - 2, 40, size_names, NSIZES, cur);
		if (c >= 0)
			apply_char(CA_SIZE, 0, nw_atoi(size_names[c], -1) * 2);
		break;
	}
	case T_B: apply_char(CA_FLAGS, RF_B, -1); break;
	case T_I: apply_char(CA_FLAGS, RF_I, -1); break;
	case T_U: apply_char(CA_FLAGS, RF_U, -1); break;
	case T_AL: case T_AC: case T_AR: case T_AJ: apply_para(PA_ALIGN, k - T_AL); break;
	case T_BUL: apply_para(PA_LIST, LI_BULLET); break;
	case T_NUM: apply_para(PA_LIST, LI_NUMBER); break;
	case T_OUT: apply_para(PA_INDENT, -1); break;
	case T_IN: apply_para(PA_INDENT, 1); break;
	}
	return 1;
}

/* ---- pop-up lists ---- */

int popup(int x, int y, int w, const char *const *items, int n, int cur)
{
	return popup_on(win, x, y, w, items, n, cur, W, H);
}

int popup_on(int wnd, int x, int y, int w, const char *const *items, int n, int cur, int mw, int mh)
{
	const struct face *f = ui_face(0, 12);
	int ih = 15, h = n * ih + 3, i, sel = cur, chosen = -1, first_up = 1;
	struct canvas c;
	struct nug_event e;

	memset(&c, 0, sizeof(c));
	if (y + h + 2 > mh)
		y = mh - h - 2;
	if (y < 0)
		y = 0;
	if (x + w + 2 > mw)
		x = mw - w - 2;
	if (cv_new(&c, w + 2, h + 2))
		return -1;
	for (;;) {
		memset(c.bits, 0, c.stride * c.h);
		cv_frame(&c, 0, 0, w, h);
		cv_fill(&c, 2, h, w + 2, h + 2, 1);		/* (its shadow) */
		cv_fill(&c, w, 2, w + 2, h + 2, 1);
		for (i = 0; i < n; i++) {
			int iy = 2 + i * ih;

			if (i == cur)
				cv_glyph(&c, f, 4, iy + 11, 0x95);	/* (a mark by the current) */
			cv_str(&c, f, 14, iy + 11, items[i]);
			if (i == sel)
				cv_fill(&c, 1, iy - 1, w - 1, iy + ih - 1, 2);
		}
		nug_bits(wnd, x, y, c.w, c.h, (const unsigned short *)c.bits, NUG_COPY);
		if (nug_event(&e, -1) < 0)
			break;
		if (e.win != wnd)
			continue;
		if (e.type == NUG_DRAG || e.type == NUG_MOVE || e.type == NUG_DOWN || e.type == NUG_UP) {
			int in = e.x >= x && e.x < x + w && e.y >= y + 2 && e.y < y + 2 + n * ih;

			sel = in ? (e.y - y - 2) / ih : -1;
			if (e.type == NUG_UP) {
				if (in) {
					chosen = sel;
					break;
				}
				if (first_up && e.y < y) {	/* (let go on its button: stays open) */
					first_up = 0;
					nug_moves(wnd, 1);
					continue;
				}
				break;
			}
			if (e.type == NUG_DOWN && !in)
				break;
		} else if (e.type == NUG_KEY) {
			if (e.key[0] == 13 && sel >= 0) {
				chosen = sel;
				break;
			}
			if (e.key[0] == 27 && e.n == 3 && e.key[2] == 'A' && sel > 0)
				sel--;
			else if (e.key[0] == 27 && e.n == 3 && e.key[2] == 'B' && sel < n - 1)
				sel++;
			else if (e.key[0] == 27 && e.n == 1)
				break;
		} else if (e.type == NUG_CLOSED)
			break;
	}
	nug_moves(wnd, 0);
	nw_free(c.bits);
	if (wnd != win)
		return chosen;		/* (a dialog's: it draws itself again) */
	/* what was under it: the page view's picture, and the toolbar */
	if (y + h + 2 > VIEW_Y)
		cv_send(&CV, 0, VIEW_Y, y - VIEW_Y, y + h + 2 - VIEW_Y);
	if (y < VIEW_Y)
		draw_ruler();
	return chosen;
}

/* ---- the ruler ---- */

static int ru_drag = -1, ru_val;

void draw_ruler(void)
{
	struct para *p = D->p[V.sb.p];
	const struct face *f = face_get(FAM_HELV, 0, 8);
	int x0 = -V.vx, x1 = D->pw - V.vx, i, li = p->a.li, fi = p->a.fi;

	memset(RUC.bits, 0, RUC.stride * RUC.h);
	cv_fill(&RUC, 0, 0, vw, RU_H, 3);
	cv_fill(&RUC, x0, 2, x1, RU_H - 3, 0);
	cv_fill(&RUC, x0, 2, x0 + D->ml, RU_H - 3, 3);	/* the margins: gray */
	cv_fill(&RUC, x1 - D->mr, 2, x1, RU_H - 3, 3);
	cv_fill(&RUC, x0, RU_H - 3, x1, RU_H - 2, 1);
	for (i = 0; i <= D->pw - D->ml; i += 9) {	/* every eighth of an inch */
		int x = x0 + D->ml + i, t = i % 72 == 0 ? 6 : i % 36 == 0 ? 4 : i % 18 == 0 ? 3 : 1;

		if (x >= x1)
			break;
		cv_fill(&RUC, x, RU_H - 3 - t, x + 1, RU_H - 3, 1);
		if (i % 72 == 0 && i && f) {
			char n[3] = { (char)('0' + i / 72 % 10), 0, 0 };

			cv_str(&RUC, f, x - 2, RU_H - 9, n);
		}
	}
	if (p->a.list && li <= 0)
		li = 36 * (p->a.level + 1), fi = fi >= 0 ? -18 : fi;
	/* the markers: the first line's (top), the left (bottom), the right --
	 * the one dragged where it's got to (the first line's with the left) */
	{
		int lx = D->ml + li, fx = lx + fi, rx = D->pw - D->mr - p->a.ri;

		if (ru_drag == 0)
			fx = D->ml + ru_val;
		else if (ru_drag == 1)
			lx = D->ml + ru_val, fx = lx + fi;
		else if (ru_drag == 2)
			rx = D->pw - D->mr - ru_val;
		fx += x0, lx += x0, rx += x0;
		for (i = 0; i < 4; i++) {
			cv_fill(&RUC, fx - 3 + i, 1 + i, fx + 4 - i, 2 + i, 1);		/* (down) */
			cv_fill(&RUC, lx - i, RU_H - 6 + i, lx + 1 + i, RU_H - 5 + i, 1);	/* (up) */
			cv_fill(&RUC, rx - i, RU_H - 6 + i, rx + 1 + i, RU_H - 5 + i, 1);
		}
	}
	for (i = 0; i < p->a.tabn; i++) {			/* its tab stops: └ */
		int x = x0 + D->ml + p->a.tab[i];

		cv_fill(&RUC, x, RU_H - 8, x + 1, RU_H - 3, 1);
		cv_fill(&RUC, x, RU_H - 4, x + 4, RU_H - 3, 1);
	}
	cv_send(&RUC, 0, TB_H, 0, RU_H);
	nug_fill(win, vw, TB_H, W, VIEW_Y, NUG_WHITE);
}

int ruler_click(int x, int y)
{
	struct para *p = D->p[V.sb.p];
	int li = p->a.li, fi = p->a.fi, dx = x + V.vx - D->ml;

	if (y < TB_H || y >= VIEW_Y || x >= vw)
		return 0;
	if (p->a.list && li <= 0)
		li = 36 * (p->a.level + 1), fi = fi >= 0 ? -18 : fi;
	if (y < TB_H + RU_H / 2 && dx >= li + fi - 5 && dx <= li + fi + 5)
		ru_drag = 0, ru_val = li + fi;
	else if (dx >= li - 5 && dx <= li + 5)
		ru_drag = 1, ru_val = li;
	else if (dx >= D->pw - D->ml - D->mr - p->a.ri - 5 && dx <= D->pw - D->ml - D->mr - p->a.ri + 5)
		ru_drag = 2, ru_val = p->a.ri;
	else
		return 1;
	return 1;
}

int ruler_dragging(void) { return ru_drag >= 0; }

void ruler_drag(int x)
{
	int dx = x + V.vx - D->ml, tw = D->pw - D->ml - D->mr;

	dx = (dx + 4) / 9 * 9;			/* (to an eighth of an inch) */
	if (ru_drag == 2)
		dx = tw - dx;
	if (dx < -D->ml)
		dx = -D->ml;
	if (dx > tw - 36)
		dx = tw - 36;
	ru_val = dx;
	draw_ruler();
}

void ruler_up(void)
{
	int d = ru_drag, v = ru_val;
	struct para *p = D->p[V.sb.p];
	int li = p->a.li, fi = p->a.fi;

	if (d < 0)
		return;
	ru_drag = -1;
	if (p->a.list && li <= 0)
		li = 36 * (p->a.level + 1), fi = fi >= 0 ? -18 : fi;
	if (d == 0)
		apply_para(PA_FI, v - li);
	else if (d == 1) {
		apply_para(PA_FI, fi + li - v);	/* (the first line stays put) */
		apply_para(PA_LI, v);
	} else
		apply_para(PA_RI, v);
	draw_ruler();
}

/* ---- the scroll bar ---- */

static int sb_grab, sb_thumb_y;

static void thumb(int *t0, int *t1)
{
	int track = vh - 2 * SB_W, th = 16, m = max_vy();

	*t0 = SB_W + (m ? (int)((long long)V.vy * (track - th) / m) : 0);
	*t1 = *t0 + th;
}

void draw_scrollbar(void)
{
	int t0, t1, i;

	memset(SBC.bits, 0, SBC.stride * SBC.h);
	cv_fill(&SBC, 0, 0, 1, vh, 1);
	cv_fill(&SBC, 1, SB_W, SB_W, vh - SB_W, 3);
	cv_fill(&SBC, 0, SB_W - 1, SB_W, SB_W, 1);
	cv_fill(&SBC, 0, vh - SB_W, SB_W, vh - SB_W + 1, 1);
	for (i = 0; i < 5; i++) {			/* the arrows */
		cv_fill(&SBC, 8 - i, 5 + i, 9 + i, 6 + i, 1);
		cv_fill(&SBC, 8 - i, vh - 6 - i, 9 + i, vh - 5 - i, 1);
	}
	if (max_vy()) {
		thumb(&t0, &t1);
		if (sb_held == 3)
			t0 = sb_thumb_y, t1 = t0 + 16;
		cv_fill(&SBC, 1, t0, SB_W, t1, 0);
		cv_fill(&SBC, 1, t0, SB_W, t0 + 1, 1);
		cv_fill(&SBC, 1, t1 - 1, SB_W, t1, 1);
	} else
		cv_fill(&SBC, 1, SB_W, SB_W, vh - SB_W, 0);
	cv_send(&SBC, vw, VIEW_Y, 0, vh);
}

int scrollbar_click(int x, int y, int clicks)
{
	int t0, t1, yy = y - VIEW_Y;

	(void)clicks;
	if (x < vw || y < VIEW_Y || y >= VIEW_Y + vh)
		return 0;
	thumb(&t0, &t1);
	if (yy < SB_W)
		sb_held = 1, view_scroll_to(V.vy - 24);
	else if (yy >= vh - SB_W)
		sb_held = 2, view_scroll_to(V.vy + 24);
	else if (yy >= t0 && yy < t1 && max_vy())
		sb_held = 3, sb_grab = yy - t0, sb_thumb_y = t0;
	else if (yy < t0)
		sb_held = 4, view_scroll_to(V.vy - vh + 24);
	else
		sb_held = 5, view_scroll_to(V.vy + vh - 24);
	return 1;
}

void scrollbar_drag(int x, int y)
{
	int track = vh - 2 * SB_W - 16, t;

	(void)x;
	if (sb_held != 3)
		return;
	t = y - VIEW_Y - sb_grab;
	if (t < SB_W)
		t = SB_W;
	if (t > SB_W + track)
		t = SB_W + track;
	sb_thumb_y = t;
	view_scroll_to(track ? (int)((long long)(t - SB_W) * max_vy() / track) : 0);
	draw_scrollbar();
}

/* (held on an arrow or the track: repeats, from the main loop's timeout) */
void scrollbar_repeat(void)
{
	if (sb_held == 1) view_scroll_to(V.vy - 24);
	else if (sb_held == 2) view_scroll_to(V.vy + 24);
	else if (sb_held == 4) view_scroll_to(V.vy - vh + 24);
	else if (sb_held == 5) view_scroll_to(V.vy + vh - 24);
}

void scrollbar_up(void)
{
	sb_held = 0;
	draw_scrollbar();
}

/* ---- the status line ---- */

void count_words(void)
{
	int i, k, w = 0;

	for (i = 0; i < D->np; i++) {
		struct para *p = D->p[i];
		int in = 0;

		for (k = 0; k < p->n; k++) {
			int sp = p->t[k] <= ' ' || p->t[k] == 0xA0;

			if (!sp && !in)
				w++;
			in = !sp;
		}
	}
	words_n = w;
	words_dirty = 0;
}

static void put_n(char *s, int v)
{
	char t[12];
	int i = 0, k = 0;

	do {
		if (k && k % 3 == 0)
			t[i++] = ',';
		t[i++] = '0' + v % 10;
		k++;
	} while ((v /= 10));
	while (i)
		*s++ = t[--i];
	*s = 0;
}

void draw_status(void)
{
	const struct face *f = ui_face(0, 10);
	char s[96], n[16];
	int x, y = 0;

	memset(STC.bits, 0, STC.stride * STC.h);
	cv_fill(&STC, 0, 0, W, 1, 1);
	if (caret_xy(D, V.sb, &x, &y, &x))
		;
	strcpy(s, "Page ");
	put_n(n, line_page(D, y) + 1);
	strcat(s, n);
	strcat(s, " of ");
	put_n(n, D->npages);
	strcat(s, n);
	strcat(s, "    ");
	put_n(n, words_n);
	strcat(s, n);
	strcat(s, words_n == 1 ? " word" : " words");
	if (words_dirty)
		strcat(s, "...");
	cv_str(&STC, f, 6, 11, s);
	if (D->dirty) {
		const char *m = "Edited";

		cv_str(&STC, f, W - SB_W - 8 - text_w(f, m), 11, m);
	}
	{
		const char *fn = doc_fmt >= 0 ? fmt_title[doc_fmt] : "New document";

		cv_str(&STC, f, W / 2 - text_w(f, fn) / 2, 11, fn);
	}
	/* the size box, ours (NUG_OWN_GROW): the status line's right end,
	 * under the scroll bar -- one bar along the bottom, not two */
	{
		int gx = W - SB_W, gy = (ST_H - 9) / 2;

		cv_fill(&STC, gx, 0, gx + 1, ST_H, 1);
		cv_frame(&STC, gx + 6, gy + 3, gx + 13, gy + 10);
		cv_fill(&STC, gx + 7, gy + 4, gx + 12, gy + 9, 0);
		cv_frame(&STC, gx + 4, gy + 1, gx + 10, gy + 7);
	}
	cv_send(&STC, 0, H - ST_H, 0, ST_H);
}

void draw_chrome(void)
{
	draw_toolbar();
	draw_ruler();
	draw_scrollbar();
	draw_status();
}

void expose(int x0, int y0, int x1, int y1)
{
	if (y0 < TB_H)
		cv_send(&TBC, 0, 0, y0, y1);
	if (y1 > TB_H && y0 < VIEW_Y)
		draw_ruler();
	if (y1 > VIEW_Y && y0 < VIEW_Y + vh) {
		if (x0 < vw)
			cv_send(&CV, 0, VIEW_Y, y0 - VIEW_Y, y1 - VIEW_Y);
		if (x1 > vw)
			cv_send(&SBC, vw, VIEW_Y, y0 - VIEW_Y, y1 - VIEW_Y);
	}
	if (y1 > H - ST_H)
		cv_send(&STC, 0, H - ST_H, 0, ST_H);
	(void)x1;
}

void pointer_areas(void)
{
	short a[5] = { 0, VIEW_Y, (short)vw, (short)(VIEW_Y + vh), NUG_PTR_IBEAM };

	nug_pointer_areas(win, a, 1);
}
