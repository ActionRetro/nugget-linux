/*
 * NugWrite: a word processor for Nugget Linux, on the desktop's SDK, for
 * the Plus, the Lisa and the 68030/68040 Macs. It reads and writes Word
 * (.docx and Word 97-2003's .doc), OpenDocument (.odt), RTF, HTML and
 * plain text (and reads Windows Write), and lays its pages out as they
 * print: fonts, sizes, bold, italic, underline, strikethrough, super-
 * and subscripts; paragraph styles, alignment, indents, spacing, bullets
 * and numbers, page breaks, headers and footers.
 *
 * app.c: the events -- typing, the mouse, the keys, the menus -- and the
 * edits, each with its undo.
 *
 * The Plus's keyboard has no arrows: Option with I, J, K, L moves the
 * caret (up, left, down, right), and Option-U, Option-O go to a line's
 * start and end.
 */
#include "app.h"
#include <time.h>

int win = -1, W, H, vw, vh;
struct doc *D;
struct view V;
struct canvas CV;
struct run typing;
int typing_set;
char doc_name[64];
int doc_fmt = -1;
int lisa;
static int goal_x = -1;		/* (up and down keep to a column) */
static int dragging;		/* the mouse selecting */
static int drag_clicks;
static struct pos drag_anchor_a, drag_anchor_b;

/* ---- menus ---- */

enum {
	M_NEW = 1, M_OPEN, M_SAVE, M_SAVEAS, M_PAGE, M_INFO,
	M_REDO, M_FIND, M_FINDNEXT,
	M_PGBRK, M_LB, M_PGNUM, M_PGCNT, M_DATE, M_EMDASH, M_ENDASH, M_BULLET, M_HDR,
	M_B, M_I, M_U, M_S, M_SUP, M_SUB, M_PLAIN,
	M_AL, M_AC, M_AR, M_AJ, M_BUL, M_NUM, M_IND, M_OUTD,
	M_LS1, M_LS115, M_LS15, M_LS2, M_PARA, M_BRKBEFORE,
	M_STYLE = 0x200,		/* + the style */
	M_FAM = 0x300,			/* + the family */
	M_SIZE = 0x400,			/* + half-points */
	M_BIGGER = 0x500, M_SMALLER,
};
static const u8 menu_sizes[] = { 8, 9, 10, 11, 12, 14, 16, 18, 24, 36, 48, 72 };

static void menus_make(void)
{
	int m, i;

	nug_item(NUG_FILE, "New", M_NEW, 'N');
	nug_item(NUG_FILE, "Open...", M_OPEN, 'O');
	nug_item(NUG_FILE, "-", 0, 0);
	nug_item(NUG_FILE, "Save", M_SAVE, 'S');
	nug_item(NUG_FILE, "Save As...", M_SAVEAS, 0);
	nug_item(NUG_FILE, "-", 0, 0);
	nug_item(NUG_FILE, "Page Setup...", M_PAGE, 0);
	nug_item(NUG_FILE, "Word Count...", M_INFO, 0);
	nug_item(NUG_FILE, "-", 0, 0);

	nug_item(NUG_EDIT, "Undo", NUG_MUNDO, 'Z');
	nug_item(NUG_EDIT, "Redo", M_REDO, 'Y');
	nug_item(NUG_EDIT, "-", 0, 0);
	nug_item(NUG_EDIT, "Cut", NUG_MCUT, 'X');
	nug_item(NUG_EDIT, "Copy", NUG_MCOPY, 'C');
	nug_item(NUG_EDIT, "Paste", NUG_MPASTE, 'V');
	nug_item(NUG_EDIT, "Clear", NUG_MCLEAR, 0);
	nug_item(NUG_EDIT, "-", 0, 0);
	nug_item(NUG_EDIT, "Select All", NUG_MSELALL, 'A');
	nug_item(NUG_EDIT, "-", 0, 0);
	nug_item(NUG_EDIT, "Find & Replace...", M_FIND, 'F');
	nug_item(NUG_EDIT, "Find Next", M_FINDNEXT, 'G');

	m = nug_menu("Insert");
	nug_item(m, "Page Break", M_PGBRK, 'K');
	nug_item(m, "Line Break", M_LB, 0);
	nug_item(m, "-", 0, 0);
	nug_item(m, "Page Number", M_PGNUM, 0);
	nug_item(m, "Page Count", M_PGCNT, 0);
	nug_item(m, "Date", M_DATE, 0);
	nug_item(m, "-", 0, 0);
	nug_item(m, "Em Dash", M_EMDASH, 0);
	nug_item(m, "En Dash", M_ENDASH, 0);
	nug_item(m, "Bullet", M_BULLET, 0);
	nug_item(m, "-", 0, 0);
	nug_item(m, "Header & Footer...", M_HDR, 0);

	m = nug_menu("Format");
	nug_item(m, "Bold", M_B, 'B');
	nug_item(m, "Italic", M_I, 'I');
	nug_item(m, "Underline", M_U, 'U');
	nug_item(m, "Strikethrough", M_S, 0);
	nug_item(m, "Superscript", M_SUP, 0);
	nug_item(m, "Subscript", M_SUB, 0);
	nug_item(m, "Plain Text", M_PLAIN, 'T');
	nug_item(m, "-", 0, 0);
	nug_item(m, "Align Left", M_AL, 'L');
	nug_item(m, "Center", M_AC, 'E');
	nug_item(m, "Align Right", M_AR, 'R');
	nug_item(m, "Justify", M_AJ, 'J');
	nug_item(m, "-", 0, 0);
	nug_item(m, "Bullets", M_BUL, 0);
	nug_item(m, "Numbering", M_NUM, 0);
	nug_item(m, "Increase Indent", M_IND, 'M');
	nug_item(m, "Decrease Indent", M_OUTD, 0);
	nug_item(m, "-", 0, 0);
	nug_item(m, "Single Spacing", M_LS1, 0);
	nug_item(m, "1.15 Spacing", M_LS115, 0);
	nug_item(m, "1.5 Spacing", M_LS15, 0);
	nug_item(m, "Double Spacing", M_LS2, 0);
	nug_item(m, "-", 0, 0);
	nug_item(m, "Page Break Before", M_BRKBEFORE, 0);
	nug_item(m, "Paragraph...", M_PARA, 0);

	m = nug_menu("Style");
	for (i = 0; i < ST_N; i++)
		nug_item(m, st_name[i], M_STYLE + i, i == 0 ? '0' : i >= ST_H1 && i <= ST_H3 ? '1' + i - ST_H1 : 0);

	m = nug_menu("Font");
	for (i = 0; i < fam_n; i++)
		if (fam_have & (1u << i))
			nug_item(m, fam_name[i], M_FAM + i, 0);
	nug_item(m, "-", 0, 0);
	for (i = 0; i < (int)sizeof(menu_sizes); i++) {
		char t[12];
		int s = menu_sizes[i];

		t[0] = s >= 10 ? '0' + s / 10 : '0' + s;
		t[1] = s >= 10 ? '0' + s % 10 : 0;
		t[2] = 0;
		strcat(t, " Point");
		nug_item(m, t, M_SIZE + s * 2, 0);
	}
	nug_item(m, "-", 0, 0);
	nug_item(m, "Bigger", M_BIGGER, 0);
	nug_item(m, "Smaller", M_SMALLER, 0);

	nug_help("NugWrite",
		 "NugWrite\n"
		 "A word processor: it opens and saves Word documents (.docx and the older .doc), "
		 "OpenDocument (.odt, LibreOffice's), Rich Text (.rtf), web pages and plain text.\n"
		 "\n"
		 "The toolbar: the paragraph's style, the font and its size; bold, italic and "
		 "underline; the alignments; bullets, numbers and the indent. Drag the ruler's "
		 "markers to set a paragraph's indents (the top one: its first line).\n"
		 "\n"
		 "Keys: Command-B, I and U for bold, italic and underline; Command-L, E, R and J "
		 "align; Command-0 Normal, 1 to 3 the headings; Command-K a page break. "
		 "Shift-Return breaks a line. Tab in a list indents it (Shift-Tab back).\n"
		 "\n"
		 "Without arrow keys (the Plus's keyboard): Option with I, J, K and L moves up, "
		 "left, down and right; Option-U and Option-O go to the line's start and end. "
		 "Hold Shift to select as you go.");
	nug_about("NugWrite\n"
		  "A word processor for Nugget Linux.\n"
		  "Word (.docx, .doc), OpenDocument (.odt), RTF, HTML and text.\n"
		  "Fonts: Adobe's 75-dpi bitmap fonts, from X11"
#ifdef SE30
		  "; and Lora, EB Garamond, PT Serif, Open Sans, Roboto, PT Sans, DejaVu Sans "
		  "and Hack, drawn as bitmaps (their licenses: /usr/share/nugwrite/licenses)"
#endif
		  ".");
}

static struct run *sel_look(void)
{
	return cur_look();
}

static void undo_menus(void);

void menus_now(void)
{
	struct run *r = sel_look();
	struct para *p = D->p[V.sb.p];
	int i, fam = r->font < D->nf ? fam_of_name(D->fname[r->font]) : 0, sel = has_sel();

	nug_item_enable(NUG_MCUT, sel);
	nug_item_enable(NUG_MCOPY, sel);
	nug_item_enable(NUG_MCLEAR, sel);
	nug_item_enable(NUG_MPASTE, 1);
	nug_item_enable(NUG_MSELALL, 1);
	undo_menus();		/* (Undo, Redo: on when there's one to do) */
	nug_item_check(M_B, r->flags & RF_B);
	nug_item_check(M_I, r->flags & RF_I);
	nug_item_check(M_U, r->flags & RF_U);
	nug_item_check(M_S, r->flags & RF_S);
	nug_item_check(M_SUP, r->flags & RF_SUP);
	nug_item_check(M_SUB, r->flags & RF_SUB);
	nug_item_check(M_AL, p->a.align == AL_LEFT);
	nug_item_check(M_AC, p->a.align == AL_CENTER);
	nug_item_check(M_AR, p->a.align == AL_RIGHT);
	nug_item_check(M_AJ, p->a.align == AL_JUST);
	nug_item_check(M_BUL, p->a.list == LI_BULLET);
	nug_item_check(M_NUM, p->a.list == LI_NUMBER);
	nug_item_check(M_LS1, p->a.ls == 100);
	nug_item_check(M_LS115, p->a.ls == 115);
	nug_item_check(M_LS15, p->a.ls == 150);
	nug_item_check(M_LS2, p->a.ls == 200);
	nug_item_check(M_BRKBEFORE, p->a.flags & PF_PAGEBRK);
	for (i = 0; i < ST_N; i++)
		nug_item_check(M_STYLE + i, p->a.style == i);
	for (i = 0; i < fam_n; i++)
		if (fam_have & (1u << i))
			nug_item_check(M_FAM + i, fam == i);
	for (i = 0; i < (int)sizeof(menu_sizes); i++)
		nug_item_check(M_SIZE + menu_sizes[i] * 2, r->size == menu_sizes[i] * 2);
}

void title_now(void)
{
	char t[80] = "NugWrite: ";

	strcat(t, doc_name[0] ? doc_name : "Untitled");
	nug_title(win, t);
}

/* ---- the selection ---- */

void sel_order(struct pos *a, struct pos *b)
{
	if (pos_cmp(*a, *b) > 0) {
		struct pos t = *a;

		*a = *b;
		*b = t;
	}
}

int has_sel(void)
{
	return pos_cmp(V.sa, V.sb) != 0;
}

static void mark_span(struct pos a, struct pos b)
{
	int x, y0, h0, y1, h1;

	sel_order(&a, &b);
	if (caret_xy(D, a, &x, &y0, &h0) && caret_xy(D, b, &x, &y1, &h1)) {
		struct line *l;
		struct para *pb = D->p[b.p];

		l = &pb->ln[line_of(pb, b.o)];
		view_mark(y0 - 1, (l->y + l->h > y1 + h1 ? l->y + l->h : y1 + h1) + 1);
		l = &D->p[a.p]->ln[line_of(D->p[a.p], a.o)];
		view_mark(l->y - 1, l->y + 1);
	}
}

static int last_para_shown = -1;

static void chrome_after_move(void)
{
	draw_toolbar();
	if (V.sb.p != last_para_shown) {
		draw_ruler();
		last_para_shown = V.sb.p;
	}
	draw_status();
}

void set_caret(struct pos p, int extend)
{
	lay_doc(D);
	if (p.p < 0)
		p.p = 0, p.o = 0;
	if (p.p >= D->np)
		p.p = D->np - 1, p.o = D->p[p.p]->n;
	if (p.o > D->p[p.p]->n)
		p.o = D->p[p.p]->n;
	if (p.o < 0)
		p.o = 0;
	mark_span(V.sa, V.sb);
	V.sb = p;
	if (!extend)
		V.sa = p;
	mark_span(V.sa, V.sb);
	typing_set = 0;
	view_flush();
	view_caret_shown();
	chrome_after_move();
}

/* ---- undo ---- */

#define UMAX 32
struct urec {
	int p0, n;		/* the paragraphs it covers now */
	struct doc *saved;	/* what they were */
	struct pos sa, sb;
	int kind;
};
static struct urec U[UMAX], R[UMAX];
static int nu, nr;
static int pend = -1, pend_np;	/* the record being made: the paragraphs then */
static int coalesce;		/* typing goes on into the last record */
enum { UT_EDIT, UT_TYPE, UT_DEL };

static void ufree(struct urec *r)
{
	doc_free(r->saved);
	r->saved = NULL;
}

void undo_clear(void)
{
	while (nu)
		ufree(&U[--nu]);
	while (nr)
		ufree(&R[--nr]);
	coalesce = 0;
}

void undo_mark(int p0, int p1, int kind)
{
	struct urec *r;
	struct pos a, b;

	if (kind != UT_EDIT && coalesce == kind && nu && U[nu - 1].p0 == p0 && U[nu - 1].n == 1 && p1 == p0) {
		pend = -1;			/* (on into the last one) */
		return;
	}
	while (nr)
		ufree(&R[--nr]);
	if (nu == UMAX) {
		ufree(&U[0]);
		memmove(U, U + 1, (UMAX - 1) * sizeof(*U));
		nu--;
	}
	r = &U[nu];
	a.p = p0, a.o = 0;
	b.p = p1, b.o = D->p[p1]->n;
	r->saved = doc_copy(D, a, b);
	if (!r->saved) {
		pend = -1;
		return;
	}
	r->p0 = p0;
	r->n = p1 - p0 + 1;
	r->sa = V.sa, r->sb = V.sb;
	r->kind = kind;
	pend = nu++;
	pend_np = D->np;
	coalesce = kind == UT_EDIT ? 0 : kind;
}

void undo_end(void)
{
	if (pend >= 0)
		U[pend].n += D->np - pend_np;
	pend = -1;
}

static void swap_in(struct urec *from, struct urec *to)
{
	struct pos a, b;
	int i;

	a.p = from->p0, a.o = 0;
	b.p = from->p0 + from->n - 1, b.o = D->p[b.p]->n;
	to->saved = doc_copy(D, a, b);
	to->p0 = from->p0;
	to->n = from->saved->np;
	to->sa = V.sa, to->sb = V.sb;
	to->kind = UT_EDIT;
	for (i = 0; i < from->n; i++)
		doc_remove_para(D, from->p0);
	for (i = 0; i < from->saved->np; i++)
		doc_insert_para(D, from->p0 + i, from->saved->p[i]);
	from->saved->np = 0;
	ufree(from);
	V.sa = from->sa, V.sb = from->sb;
	D->dirty = 1;
	coalesce = 0;
	lay_mark(D, from->p0);
	view_all();
	set_caret(V.sb, 1);
	words_dirty = 1;
}

static void undo_menus(void)
{
	nug_item_enable(NUG_MUNDO, nu > 0);
	nug_item_enable(M_REDO, nr > 0);
}

static void do_undo(void)
{
	if (!nu || nr == UMAX) {
		nug_beep();
		return;
	}
	nu--;
	swap_in(&U[nu], &R[nr]);
	nr++;
}

static void do_redo(void)
{
	if (!nr || nu == UMAX) {
		nug_beep();
		return;
	}
	nr--;
	swap_in(&R[nr], &U[nu]);
	nu++;
}

/* ---- edits: what they change, laid out and drawn ---- */

static int ed_p0, ed_next_y, ed_np;

static int next_y(int p)
{
	if (p + 1 < D->np && D->p[p + 1]->nln)
		return D->p[p + 1]->ln[0].y;
	return doc_height(D);
}

static void begin_edit(int p0, int p1, int kind)
{
	lay_doc(D);
	undo_mark(p0, p1, kind);
	ed_p0 = p0;
	ed_next_y = next_y(p1);
	ed_np = D->np - p1;		/* (the paragraphs after: as many after) */
	mark_span(V.sa, V.sb);
}

static void end_edit(void)
{
	int p1 = D->np - ed_np, to_end;

	undo_end();
	lay_doc(D);
	if (p1 < ed_p0)
		p1 = ed_p0;
	to_end = next_y(p1) != ed_next_y;
	view_mark_para(ed_p0 > 0 ? ed_p0 - 1 : 0, p1, to_end);
	D->dirty = 1;
	words_dirty = 1;
}

void changed_from(int p0, int to_end)
{
	lay_doc(D);
	view_mark_para(p0, p0, to_end);
	view_flush();
}

static struct pos delete_sel(void)
{
	struct pos a = V.sa, b = V.sb;

	sel_order(&a, &b);
	doc_delete(D, a, b);
	V.sa = V.sb = a;
	return a;
}

static void type_text(const u8 *s, int n)
{
	struct pos at;
	struct run r;
	int sel = has_sel();

	{
		struct pos a = V.sa, b = V.sb;

		sel_order(&a, &b);
		begin_edit(a.p, b.p, sel ? UT_EDIT : UT_TYPE);
	}
	r = typing_set ? typing : *run_at(D->p[V.sb.p], V.sb.o);
	if (sel) {
		struct pos a = V.sa, b = V.sb;

		sel_order(&a, &b);
		if (!typing_set)
			r = *run_at(D->p[a.p], a.o + 1);
		delete_sel();
	}
	at = V.sb;
	if (doc_insert(D, at, s, n, &r) < 0) {
		nug_beep();
		alert("There isn't enough memory for more text.");
	}
	end_edit();
	at.o += n;
	V.sa = V.sb = at;
	typing_set = 0;
	typing = r;
	view_flush();
	set_caret(at, 0);
	/* (typing on in the same looks: the run they made) */
	typing = r;
	typing_set = 0;
}

static void do_return(int shift)
{
	struct para *p;

	if (shift) {
		u8 lb = NW_LB;

		type_text(&lb, 1);
		return;
	}
	p = D->p[V.sb.p];
	if (!has_sel() && p->a.list && !p->n) {	/* (an empty list item: the list ends) */
		apply_para(PA_LIST, p->a.list);
		return;
	}
	{
		struct pos a = V.sa, b = V.sb;

		sel_order(&a, &b);
		begin_edit(a.p, b.p, UT_EDIT);
	}
	if (has_sel())
		delete_sel();
	if (doc_split(D, V.sb) < 0)
		nug_beep();
	end_edit();
	{
		struct pos n = { V.sb.p + 1, 0 };

		set_caret(n, 0);
	}
}

static void do_delete(int forward)
{
	struct pos a = V.sa, b = V.sb;

	if (!has_sel()) {
		struct para *p = D->p[a.p];

		if (!forward) {
			if (!a.o && p->a.list) {	/* (at a list item's start: out of the list) */
				apply_para(PA_LIST, p->a.list);
				return;
			}
			if (!a.o && (p->a.li > 0 || p->a.fi > 0) && !a.p) {
				apply_para(PA_LI, 0);
				return;
			}
			if (a.o)
				a.o--;
			else if (a.p)
				a.p--, a.o = D->p[a.p]->n;
			else
				return;
		} else {
			if (b.o < p->n)
				b.o++;
			else if (b.p < D->np - 1)
				b.p++, b.o = 0;
			else
				return;
		}
	}
	sel_order(&a, &b);
	begin_edit(a.p, b.p, has_sel() ? UT_EDIT : UT_DEL);
	doc_delete(D, a, b);
	end_edit();
	V.sa = V.sb = a;
	set_caret(a, 0);
}

struct run *cur_look_r(void) { return sel_look(); }

void apply_char(int what, int mask, int val)
{
	struct pos a = V.sa, b = V.sb;
	struct run *r = sel_look();

	if (what == CA_FLAGS && val < 0)
		val = r->flags & mask ? 0 : mask;	/* (toggled: by the selection's start) */
	if (!has_sel()) {
		if (!typing_set)
			typing = *run_at(D->p[V.sb.p], V.sb.o);
		switch (what) {
		case CA_FLAGS:
			typing.flags = (typing.flags & ~mask) | (val & mask);
			if (val & mask & RF_SUP) typing.flags &= ~RF_SUB;
			if (val & mask & RF_SUB) typing.flags &= ~RF_SUP;
			break;
		case CA_FONT: typing.font = val; break;
		case CA_SIZE: typing.size = val; break;
		}
		typing_set = 1;
		/* (an empty paragraph: its one run takes it, so it shows) */
		if (!D->p[V.sb.p]->n) {
			D->p[V.sb.p]->r[0] = typing;
			D->p[V.sb.p]->r[0].len = 0;
			para_touch(D, V.sb.p);
			changed_from(V.sb.p, 1);
		}
		draw_toolbar();
		draw_status();
		return;
	}
	sel_order(&a, &b);
	begin_edit(a.p, b.p, UT_EDIT);
	if (what == CA_SIZE && val < 0) {	/* (bigger, smaller: each run its own) */
		int pi, k;

		for (pi = a.p; pi <= b.p; pi++) {
			struct para *p = D->p[pi];
			int s0 = pi == a.p ? a.o : 0, s1 = pi == b.p ? b.o : p->n, st = 0;

			for (k = 0; k < p->nr; k++) {
				int rs = st, re = st + p->r[k].len;

				st = re;
				if (re > s0 && rs < s1) {
					struct pos x = { pi, rs > s0 ? rs : s0 }, y = { pi, re < s1 ? re : s1 };
					int sz = p->r[k].size + (val == -1 ? 4 : -4);

					if (sz < 8) sz = 8;
					if (sz > 144) sz = 144;
					doc_set_char(D, x, y, CA_SIZE, 0, sz);
					p = D->p[pi];
					k = -1, st = 0;	/* (the runs split: from the start, past this) */
					s0 = y.o;
					if (s0 >= s1)
						break;
				}
			}
		}
	} else
		doc_set_char(D, a, b, what, mask, val);
	end_edit();
	view_flush();
	draw_toolbar();
}

void apply_para(int what, int val)
{
	struct pos a = V.sa, b = V.sb;
	int i, all = 1;

	sel_order(&a, &b);
	if (has_sel() && b.o == 0 && b.p > a.p)
		b.p--;				/* (a selection to a paragraph's start: not that one) */
	begin_edit(a.p, b.p, UT_EDIT);
	if (what == PA_LIST)
		for (i = a.p; i <= b.p; i++)
			all &= D->p[i]->a.list == val;
	for (i = a.p; i <= b.p; i++) {
		struct pattr *pa = &D->p[i]->a;

		switch (what) {
		case PA_ALIGN: pa->align = val; break;
		case PA_LIST:
			pa->list = all ? 0 : val;
			if (pa->list)
				pa->li = pa->fi = 0;
			else
				pa->level = 0;
			break;
		case PA_INDENT:
			if (pa->list) {
				int l = pa->level + val;

				pa->level = l < 0 ? 0 : l > 8 ? 8 : l;
			} else {
				int l = pa->li + val * 36;

				pa->li = l < 0 ? 0 : l > D->pw - D->ml - D->mr - 72 ? pa->li : l;
			}
			break;
		case PA_SPACING: pa->ls = val; break;
		case PA_LI: pa->li = val; break;
		case PA_RI: pa->ri = val; break;
		case PA_FI: pa->fi = val; break;
		case PA_SB: pa->sb = val; break;
		case PA_SA: pa->sa = val; break;
		case PA_BREAK: pa->flags ^= PF_PAGEBRK; break;
		}
		para_touch(D, i);
	}
	end_edit();
	view_flush();
	view_caret_shown();
	draw_toolbar();
	draw_ruler();
	draw_status();
}

void apply_style(int st)
{
	struct pos a = V.sa, b = V.sb;
	int i;

	sel_order(&a, &b);
	begin_edit(a.p, b.p, UT_EDIT);
	for (i = a.p; i <= b.p; i++)
		doc_set_style(D, i, st);
	end_edit();
	typing_set = 0;
	view_flush();
	view_caret_shown();
	draw_toolbar();
	draw_ruler();
}

/* ---- the clipboard: plain text for every app (/tmp/.clipboard), and
 * NugWrite's own looks beside it (an RTF, used while the text's the same) */

#define CLIP "/tmp/.clipboard"
#define RCLIP "/tmp/.nugwrite-clip.rtf"

#include <fcntl.h>
#include <unistd.h>

static void put_file(const char *path, const u8 *s, unsigned n)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);

	if (fd < 0)
		return;
	while (n) {
		int k = write(fd, s, n);

		if (k <= 0)
			break;
		s += k, n -= k;
	}
	close(fd);
}

static u8 *get_file(const char *path, unsigned *n)
{
	int fd = open(path, O_RDONLY), k;
	unsigned cap = 4096;
	u8 *b;

	*n = 0;
	if (fd < 0)
		return NULL;
	b = nw_alloc(cap + 1);
	while (b && (k = read(fd, b + *n, cap - *n)) > 0) {
		*n += k;
		if (*n == cap) {
			u8 *q = nw_realloc(b, cap * 2 + 1);

			if (!q)
				break;
			b = q;
			cap *= 2;
		}
	}
	close(fd);
	if (b)
		b[*n] = 0;
	return b;
}

static void do_copy(void)
{
	struct pos a = V.sa, b = V.sb;
	struct doc *c;
	struct buf t = { 0 }, r = { 0 };
	int i, k;

	if (!has_sel())
		return;
	sel_order(&a, &b);
	c = doc_copy(D, a, b);
	if (!c) {
		alert("There isn't enough memory to copy that.");
		return;
	}
	for (i = 0; i < c->np; i++) {		/* the plain text: as typed (1252) */
		for (k = 0; k < c->p[i]->n; k++)
			b_putc(&t, c->p[i]->t[k] == NW_LB ? '\n' : c->p[i]->t[k]);
		if (i < c->np - 1)
			b_putc(&t, '\n');
	}
	put_file(CLIP, t.p ? t.p : (const u8 *)"", t.n);
	if (!write_rtf(c, &r))
		put_file(RCLIP, r.p, r.n);
	b_free(&t);
	b_free(&r);
	doc_free(c);
}

static void do_paste(void)
{
	unsigned n, rn;
	u8 *t = get_file(CLIP, &n), *r;
	struct doc *c = NULL;
	struct pos a, end;

	if (!t) {
		nug_beep();
		return;
	}
	r = get_file(RCLIP, &rn);
	if (r) {			/* (ours, if its text is the clipboard's) */
		c = read_rtf(r, rn);
		if (c) {
			struct buf pt = { 0 };
			int i, k;

			for (i = 0; i < c->np; i++) {
				for (k = 0; k < c->p[i]->n; k++)
					b_putc(&pt, c->p[i]->t[k] == NW_LB ? '\n' : c->p[i]->t[k]);
				if (i < c->np - 1)
					b_putc(&pt, '\n');
			}
			if (pt.n != n || (n && memcmp(pt.p, t, n))) {
				doc_free(c);
				c = NULL;
			}
			b_free(&pt);
		}
		nw_free(r);
	}
	if (!c) {
		/* plain text: in the looks at the caret */
		struct run look = *run_at(D->p[V.sb.p], V.sb.o);
		int i;

		c = read_txt(t, n);
		if (c && n && t[n - 1] == '\n')	/* (its last newline: a paragraph's end) */
			imp_para(c);
		if (c) {
			doc_font(c, D->fname[look.font < D->nf ? look.font : 0], -1);
			for (i = 0; i < c->np; i++) {
				struct para *p = c->p[i];
				int k;

				for (k = 0; k < p->nr; k++) {
					int len = p->r[k].len;

					p->r[k] = look;
					p->r[k].len = len;
					p->r[k].font = doc_font(c, D->fname[look.font < D->nf ? look.font : 0], -1);
					p->r[k].color = 0;
				}
				p->a = D->p[V.sb.p]->a;
			}
		}
	}
	nw_free(t);
	if (!c) {
		alert("There isn't enough memory to paste that.");
		return;
	}
	a = V.sa;
	{
		struct pos b = V.sb;

		sel_order(&a, &b);
		begin_edit(a.p, b.p, UT_EDIT);
	}
	if (has_sel())
		a = delete_sel();
	if (doc_paste(D, a, c, &end) < 0)
		alert("There isn't enough memory to paste all of that.");
	doc_free(c);
	end_edit();
	if (end.p >= D->np)
		end.p = D->np - 1;
	V.sa = V.sb = end;
	view_all();
	set_caret(end, 0);
}

static void select_all(void)
{
	struct pos a = { 0, 0 }, b;

	b.p = D->np - 1;
	b.o = D->p[b.p]->n;
	V.sa = a;
	mark_span(V.sa, V.sb);
	set_caret(b, 1);
}

/* ---- moving the caret ---- */

static int is_word(int c)
{
	return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
	       c >= 0xC0 || c == '\'' || c == 0x92;
}

static void word_at(struct pos p, struct pos *a, struct pos *b)
{
	struct para *q = D->p[p.p];
	int s = p.o, e = p.o;

	if (s < q->n && is_word(q->t[s])) {
		while (s > 0 && is_word(q->t[s - 1]))
			s--;
		while (e < q->n && is_word(q->t[e]))
			e++;
	} else if (e < q->n)
		e++;
	a->p = b->p = p.p;
	a->o = s, b->o = e;
}

static void move(int how, int shift)
{
	struct pos p = V.sb;
	struct para *q = D->p[p.p];
	int l, x, y, h;

	lay_doc(D);
	if (!shift && has_sel() && (how == 'C' || how == 'D')) {	/* (collapsed to that end) */
		struct pos a = V.sa, b = V.sb;

		sel_order(&a, &b);
		goal_x = -1;
		set_caret(how == 'C' ? b : a, 0);
		return;
	}
	switch (how) {
	case 'D':				/* left */
		if (p.o)
			p.o--;
		else if (p.p)
			p.p--, p.o = D->p[p.p]->n;
		goal_x = -1;
		break;
	case 'C':				/* right */
		if (p.o < q->n)
			p.o++;
		else if (p.p < D->np - 1)
			p.p++, p.o = 0;
		goal_x = -1;
		break;
	case 'A': case 'B': {			/* up, down */
		int dir = how == 'A' ? -1 : 1;

		if (!caret_xy(D, p, &x, &y, &h))
			return;
		if (goal_x < 0)
			goal_x = x;
		l = line_of(q, p.o) + dir;
		if (l < 0) {
			if (!p.p) {
				p.o = 0;
				break;
			}
			p.p--;
			q = D->p[p.p];
			l = q->nln - 1;
		} else if (l >= q->nln) {
			if (p.p >= D->np - 1) {
				p.o = q->n;
				break;
			}
			p.p++;
			q = D->p[p.p];
			l = 0;
		}
		p.o = line_o_at(D, q, l, goal_x);
		set_caret(p, shift);
		return;
	}
	case 'H':				/* the line's start, its end */
	case 'F':
		l = line_of(q, p.o);
		if (how == 'H')
			p.o = q->ln[l].s;
		else {
			p.o = q->ln[l].e;
			if (l < q->nln - 1 && p.o > q->ln[l].s)
				p.o--;
		}
		goal_x = -1;
		break;
	case '5': case '6': {			/* a page up, down */
		if (!caret_xy(D, p, &x, &y, &h))
			return;
		y += how == '5' ? -(vh - 24) : vh - 24;
		if (goal_x < 0)
			goal_x = x;
		p = pos_at(D, goal_x, y);
		view_scroll_to(V.vy + (how == '5' ? -(vh - 24) : vh - 24));
		set_caret(p, shift);
		return;
	}
	}
	set_caret(p, shift);
}

/* a key: what it does */
static void key(struct nug_event *e)
{
	const u8 *k = (const u8 *)e->key;
	int n = e->n, i, shift = nug_mods() & NUG_MOD_SHIFT;
	u8 buf[32];
	int bn = 0;

	for (i = 0; i < n; i++) {
		int c = k[i];

		if (c == 27 && i + 2 < n && k[i + 1] == '[') {		/* ESC [ X */
			int c2 = k[i + 2];

			if (bn)
				type_text(buf, bn), bn = 0;
			if (c2 >= 'A' && c2 <= 'D')
				move(c2, shift), i += 2;
			else if (c2 == 'H' || c2 == 'F')
				move(c2, shift), i += 2;
			else if (i + 3 < n && k[i + 3] == '~') {
				if (c2 == '3')
					do_delete(1);
				else if (c2 == '5' || c2 == '6')
					move(c2, shift);
				else if (c2 == '1' || c2 == '7')
					move('H', shift);
				else if (c2 == '4' || c2 == '8')
					move('F', shift);
				i += 3;
			} else
				i += 2;
			continue;
		}
		if (c == 27 && i + 1 < n) {		/* Option (Meta): the Plus's arrows */
			int c2 = k[i + 1] | 32, sh = shift || (k[i + 1] >= 'A' && k[i + 1] <= 'Z');

			if (bn)
				type_text(buf, bn), bn = 0;
			i++;
			switch (c2) {
			case 'i': move('A', sh); break;
			case 'k': move('B', sh); break;
			case 'j': move('D', sh); break;
			case 'l': move('C', sh); break;
			case 'u': move('H', sh); break;
			case 'o': move('F', sh); break;
			}
			continue;
		}
		if (c == 27)
			continue;
		if (c == 13 || c == 10) {
			if (bn)
				type_text(buf, bn), bn = 0;
			do_return(shift);
			continue;
		}
		if (c == 8 || c == 127) {
			if (bn)
				type_text(buf, bn), bn = 0;
			do_delete(0);
			continue;
		}
		if (c == '\t') {
			struct para *p = D->p[V.sb.p];

			if (bn)
				type_text(buf, bn), bn = 0;
			if (p->a.list && V.sb.o == 0 && !has_sel()) {
				apply_para(PA_INDENT, shift ? -1 : 1);
				continue;
			}
			buf[bn++] = '\t';
			continue;
		}
		if (c < 32)
			continue;
		if (c >= 0xC2 && c < 0xF0 && i + 1 < n && (k[i + 1] & 0xC0) == 0x80) {	/* UTF-8 */
			const u8 *s = k + i;
			unsigned u = utf8_get(&s, k + n);
			int cp = cp_from_uni(u);

			i = s - k - 1;
			if (cp >= 0)
				buf[bn++] = cp;
			continue;
		}
		if (c >= 0x80 && c < 0xA0)
			continue;
		buf[bn++] = c;		/* (Latin-1: 1252 as it is) */
	}
	if (bn)
		type_text(buf, bn);
	if (n == 1 && k[0] != 27)
		goal_x = goal_x;	/* (typing keeps no column) */
}

/* ---- the mouse ---- */

static struct pos at_point(int x, int y)
{
	return pos_at(D, x + V.vx, y - VIEW_Y + V.vy);
}

static void drag_to(struct pos p)
{
	if (drag_clicks >= 2) {			/* by words, or paragraphs */
		struct pos a, b;

		if (drag_clicks == 2)
			word_at(p, &a, &b);
		else
			a.p = b.p = p.p, a.o = 0, b.o = D->p[p.p]->n;
		if (pos_cmp(p, drag_anchor_a) < 0) {
			mark_span(V.sa, V.sb);
			V.sa = drag_anchor_b;
			set_caret(a, 1);
		} else {
			mark_span(V.sa, V.sb);
			V.sa = drag_anchor_a;
			set_caret(b, 1);
		}
		return;
	}
	if (pos_cmp(p, V.sb))
		set_caret(p, 1);
}

static void mouse(struct nug_event *e)
{
	if (e->type == NUG_DOWN) {
		if (toolbar_click(e->x, e->y))
			return;
		if (ruler_click(e->x, e->y))
			return;
		if (scrollbar_click(e->x, e->y, e->clicks))
			return;
		if (e->y >= VIEW_Y && e->y < VIEW_Y + vh) {
			struct pos p = at_point(e->x, e->y);

			goal_x = -1;
			coalesce = 0;
			dragging = 1;
			drag_clicks = e->clicks;
			if (e->clicks >= 2) {
				struct pos a, b;

				if (e->clicks == 2)
					word_at(p, &a, &b);
				else
					a.p = b.p = p.p, a.o = 0, b.o = D->p[p.p]->n;
				drag_anchor_a = a, drag_anchor_b = b;
				mark_span(V.sa, V.sb);
				V.sa = a;
				set_caret(b, 1);
			} else
				set_caret(p, nug_mods() & NUG_MOD_SHIFT);
		}
		return;
	}
	if (e->type == NUG_DRAG) {
		if (sb_held) {
			scrollbar_drag(e->x, e->y);
			return;
		}
		if (ruler_dragging()) {
			ruler_drag(e->x);
			return;
		}
		if (dragging) {
			if (e->y < VIEW_Y)
				view_scroll_to(V.vy - 16);
			else if (e->y >= VIEW_Y + vh)
				view_scroll_to(V.vy + 16);
			drag_to(at_point(e->x, e->y < VIEW_Y ? VIEW_Y : e->y >= VIEW_Y + vh ? VIEW_Y + vh - 1 : e->y));
		}
		return;
	}
	if (e->type == NUG_UP) {
		if (sb_held)
			scrollbar_up();
		if (ruler_dragging())
			ruler_up();
		dragging = 0;
	}
}

/* ---- inserting things ---- */

static void insert_date(void)
{
	static const char *const mon[] = { "January", "February", "March", "April", "May", "June", "July",
		"August", "September", "October", "November", "December" };
	time_t t = time(NULL);
	long days = t / 86400, y = 1970, m = 0;
	u8 s[32];
	int n = 0, d;
	static const u8 ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	for (;;) {
		int yl = (y % 4 == 0 && (y % 100 || y % 400 == 0)) ? 366 : 365;

		if (days < yl)
			break;
		days -= yl;
		y++;
	}
	for (m = 0; m < 12; m++) {
		int l = ml[m] + (m == 1 && (y % 4 == 0 && (y % 100 || y % 400 == 0)));

		if (days < l)
			break;
		days -= l;
	}
	d = days + 1;
	{
		const char *mn = mon[m];

		while (*mn)
			s[n++] = *mn++;
		s[n++] = ' ';
		if (d >= 10)
			s[n++] = '0' + d / 10;
		s[n++] = '0' + d % 10;
		s[n++] = ',';
		s[n++] = ' ';
		s[n++] = '0' + y / 1000;
		s[n++] = '0' + y / 100 % 10;
		s[n++] = '0' + y / 10 % 10;
		s[n++] = '0' + y % 10;
	}
	type_text(s, n);
}

static void page_break(void)
{
	do_return(0);
	{
		struct para *p = D->p[V.sb.p];

		begin_edit(V.sb.p, V.sb.p, UT_EDIT);
		p->a.flags |= PF_PAGEBRK;
		para_touch(D, V.sb.p);
		end_edit();
		view_flush();
		view_caret_shown();
	}
}

static void menu(int id)
{
	u8 c;

	if (id >= M_STYLE && id < M_STYLE + ST_N) {
		apply_style(id - M_STYLE);
		return;
	}
	if (id >= M_FAM && id < M_FAM + fam_n) {
		apply_char(CA_FONT, 0, doc_font(D, fam_real(id - M_FAM), -1));
		return;
	}
	if (id >= M_SIZE && id < M_SIZE + 256) {
		apply_char(CA_SIZE, 0, id - M_SIZE);
		return;
	}
	switch (id) {
	case M_NEW: may_lose(AFTER_NEW); break;
	case M_OPEN: may_lose(AFTER_OPEN); break;
	case M_SAVE:
		if (doc_fmt >= 0 && fmt_can_write[doc_fmt] && doc_name[0])
			save_doc(&cur_place, doc_name, doc_fmt);
		else
			dlg_open(DL_SAVE);
		break;
	case M_SAVEAS: dlg_open(DL_SAVE); break;
	case M_PAGE: dlg_open(DL_PAGE); break;
	case M_INFO: dlg_open(DL_INFO); break;
	case NUG_MUNDO: do_undo(); break;
	case M_REDO: do_redo(); break;
	case NUG_MCUT:
		if (has_sel()) {
			do_copy();
			do_delete(0);
		}
		break;
	case NUG_MCOPY: do_copy(); break;
	case NUG_MPASTE: do_paste(); break;
	case NUG_MCLEAR: if (has_sel()) do_delete(0); break;
	case NUG_MSELALL: select_all(); break;
	case M_FIND: dlg_open(DL_FIND); break;
	case M_FINDNEXT: find_next(0); break;
	case M_PGBRK: page_break(); break;
	case M_LB: c = NW_LB; type_text(&c, 1); break;
	case M_PGNUM: c = NW_PGNUM; type_text(&c, 1); break;
	case M_PGCNT: c = NW_PGCNT; type_text(&c, 1); break;
	case M_DATE: insert_date(); break;
	case M_EMDASH: c = 0x97; type_text(&c, 1); break;
	case M_ENDASH: c = 0x96; type_text(&c, 1); break;
	case M_BULLET: c = 0x95; type_text(&c, 1); break;
	case M_HDR: dlg_open(DL_HDR); break;
	case M_B: apply_char(CA_FLAGS, RF_B, -1); break;
	case M_I: apply_char(CA_FLAGS, RF_I, -1); break;
	case M_U: apply_char(CA_FLAGS, RF_U, -1); break;
	case M_S: apply_char(CA_FLAGS, RF_S, -1); break;
	case M_SUP: apply_char(CA_FLAGS, RF_SUP, -1); break;
	case M_SUB: apply_char(CA_FLAGS, RF_SUB, -1); break;
	case M_PLAIN: apply_char(CA_FLAGS, RF_B | RF_I | RF_U | RF_S | RF_SUP | RF_SUB, 0); break;
	case M_AL: apply_para(PA_ALIGN, AL_LEFT); break;
	case M_AC: apply_para(PA_ALIGN, AL_CENTER); break;
	case M_AR: apply_para(PA_ALIGN, AL_RIGHT); break;
	case M_AJ: apply_para(PA_ALIGN, AL_JUST); break;
	case M_BUL: apply_para(PA_LIST, LI_BULLET); break;
	case M_NUM: apply_para(PA_LIST, LI_NUMBER); break;
	case M_IND: apply_para(PA_INDENT, 1); break;
	case M_OUTD: apply_para(PA_INDENT, -1); break;
	case M_LS1: apply_para(PA_SPACING, 100); break;
	case M_LS115: apply_para(PA_SPACING, 115); break;
	case M_LS15: apply_para(PA_SPACING, 150); break;
	case M_LS2: apply_para(PA_SPACING, 200); break;
	case M_BRKBEFORE: apply_para(PA_BREAK, 0); break;
	case M_PARA: dlg_open(DL_PARA); break;
	case M_BIGGER: apply_char(CA_SIZE, 0, -1); break;
	case M_SMALLER: apply_char(CA_SIZE, 0, -2); break;
	}
}

/* ---- documents ---- */

static void fresh_view(void)
{
	view_init();
	V.sa.p = V.sb.p = 0;
	V.sa.o = V.sb.o = 0;
	typing_set = 0;
	goal_x = -1;
	undo_clear();
	lay_doc(D);
	view_resize();
	words_dirty = 1;
	last_para_shown = -1;
	view_all();
	draw_chrome();
	title_now();
	pointer_areas();
}

void new_doc(void)
{
	struct doc *d = doc_new();

	if (!d) {
		alert("There isn't enough memory for a new document.");
		return;
	}
	doc_font(d, "Times New Roman", -1);
	imp_para(d);
	style_pattr(ST_NORMAL, &d->p[0]->a);
	style_run(ST_NORMAL, &d->p[0]->r[0], d);
	d->dirty = 0;
	doc_free(D);
	D = d;
	doc_name[0] = 0;
	doc_fmt = -1;
	fresh_view();
}

int load_doc(struct doc *d, const char *name, int fmt)
{
	doc_free(D);
	D = d;
	strncpy(doc_name, name, sizeof(doc_name) - 1);
	doc_name[sizeof(doc_name) - 1] = 0;
	doc_fmt = fmt;
	D->dirty = 0;
	fresh_view();
	return 0;
}

int main(int argc, char **argv)
{
	struct nug_event e;
	int r;

	if (nug_init() < 0)
		return 1;
	lisa = nug_screen_w == 720;
	W = nug_screen_w - 24;
	H = nug_screen_h - 60;
	if (W > 760)
		W = 760;
	if (H > 640)
		H = 640;
	fam_of_name("");		/* (the families the build has) */
	menus_make();
	D = doc_new();
	doc_font(D, "Times New Roman", -1);
	imp_para(D);
	style_pattr(ST_NORMAL, &D->p[0]->a);
	style_run(ST_NORMAL, &D->p[0]->r[0], D);
	D->dirty = 0;
	win = nug_window(W, H, NUG_GROW | NUG_OWN_GROW | NUG_REDRAWS | NUG_ASK_CLOSE, "NugWrite: Untitled");
	if (win < 0)
		return 1;
	nug_min_size(win, 300, 160);
	view_init();
	if (view_resize() < 0)
		return 1;
	{
		extern int view_quiet;

		view_quiet = 1;		/* (drawn into the pictures: the first expose shows them) */
		if (argc > 1)
			open_path(argv[1]);
		view_all();
		draw_chrome();
		view_quiet = 0;
	}
	pointer_areas();
	for (;;) {
		int t = sb_held ? 90 : words_dirty ? 700 : -1;

		menus_now();
		r = nug_event(&e, t);
		if (r < 0)
			break;
		if (r == 0) {
			if (sb_held)
				scrollbar_repeat();
			else if (words_dirty) {
				count_words();
				draw_status();
			}
			continue;
		}
		if (dwin >= 0 && (e.win == dwin || e.type == NUG_KEY)) {
			dlg_event(&e);
			continue;
		}
		if (e.win != win && e.type != NUG_MENU)
			continue;
		switch (e.type) {
		case NUG_EXPOSE:
			expose(e.x, e.y, e.x1, e.y1);
			break;
		case NUG_SIZE:
			W = e.x, H = e.y;
			if (view_resize() < 0) {
				alert("There isn't enough memory for a window that big.");
				break;
			}
			{
				int i;

				for (i = 0; i < D->np; i++)
					D->p[i]->laid = 1;	/* (the page's the same: only the view) */
			}
			if (V.vy > doc_height(D) - vh)
				V.vy = doc_height(D) - vh > 0 ? doc_height(D) - vh : 0;
			view_all();
			draw_chrome();
			pointer_areas();
			break;
		case NUG_CLOSED:
			if (e.x == 1)
				may_lose(AFTER_QUIT);
			else
				return 0;
			break;
		case NUG_MENU:
			if (dwin >= 0) {
				if (e.x == NUG_MCOPY || e.x == NUG_MPASTE || e.x == NUG_MCUT)
					dlg_event(&e);
				break;
			}
			menu(e.x);
			break;
		case NUG_KEY:
			key(&e);
			break;
		case NUG_DOWN:
		case NUG_DRAG:
		case NUG_UP:
			mouse(&e);
			break;
		}
	}
	return 0;
}
