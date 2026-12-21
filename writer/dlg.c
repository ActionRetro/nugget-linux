/*
 * NugWrite's dialogs, each a window of its own (one at a time): Open,
 * Save As (a folder's documents, a disk to choose, the name, the
 * format), "Save changes?", Find & Replace, Paragraph, Page Setup,
 * Header & Footer, Word Count, and alerts. Drawn into a picture of their
 * own and sent whole (nothing flashes); fields are the SDK's (nugfield:
 * a selection, typing, Cut, Copy, Paste).
 */
#include "app.h"
#include <unistd.h>

int dwin = -1;
int after_ask;
static int kind;
static struct canvas DC;
static int DW, DH;

enum { C_LABEL, C_FIELD, C_BUTTON, C_CHECK, C_CYCLE, C_LIST };
struct ctl {
	u8 type, def;
	short x, y, w, h;
	const char *label;
	char text[64];		/* (a label's own, made) */
	struct nf f;
	char buf[96];
	int val, n;		/* (a check's, a cycle's choice; its choices) */
	const char *const *opts;
	int id;
};
#define NCTL 20
static struct ctl C[NCTL];
static int nc, focus = -1, held = -1;

/* the file list's */
#define NENT 96
static struct fentry ent[NENT];
static int nent, ltop, lsel = -1;
static struct place pls[6], here;
static int npl, plcur;
#define LROWS 8
#define LRH 14

static const struct face *dface(int bold)
{
	return face_get(fam_have & (1u << FAM_HELV) ? FAM_HELV : FAM_TIMES, bold, 12);
}

static int tw(const char *s)
{
	const struct face *f = dface(0);
	int w = 0;

	while (*s)
		w += face_adv(f, (u8)*s++);
	return w;
}

static void str(int x, int y, const char *s)
{
	cv_text(&DC, dface(0), x, y, (const u8 *)s, strlen(s));
}

static void frame(int x0, int y0, int x1, int y1)
{
	cv_fill(&DC, x0, y0, x1, y0 + 1, 1);
	cv_fill(&DC, x0, y1 - 1, x1, y1, 1);
	cv_fill(&DC, x0, y0, x0 + 1, y1, 1);
	cv_fill(&DC, x1 - 1, y0, x1, y1, 1);
}

static struct ctl *add(int type, int x, int y, int w, int h, const char *label, int id)
{
	struct ctl *c = &C[nc < NCTL ? nc++ : NCTL - 1];

	memset(c, 0, sizeof(*c));
	c->type = type;
	c->x = x, c->y = y, c->w = w, c->h = h;
	c->label = label;
	c->id = id;
	if (type == C_FIELD) {
		nf_init(&c->f, c->buf, sizeof(c->buf));
		if (focus < 0)
			focus = c - C;
	}
	return c;
}

static struct ctl *by_id(int id)
{
	int i;

	for (i = 0; i < nc; i++)
		if (C[i].id == id)
			return &C[i];
	return NULL;
}

static void field_text(int id, const char *s)
{
	struct ctl *c = by_id(id);

	if (c) {
		nf_set(&c->f, s);
		c->f.a = 0;			/* (all of it selected: typed over) */
	}
}

static const char *field_of(int id)
{
	struct ctl *c = by_id(id);

	return c ? c->buf : "";
}

/* ---- drawing ---- */

static void draw(void)
{
	int i;

	memset(DC.bits, 0, DC.stride * DC.h);
	for (i = 0; i < nc; i++) {
		struct ctl *c = &C[i];
		const char *l = c->text[0] ? c->text : c->label;

		switch (c->type) {
		case C_LABEL:
			str(c->x, c->y + 11, l);
			break;
		case C_BUTTON:
			frame(c->x, c->y, c->x + c->w, c->y + c->h);
			cv_fill(&DC, c->x + 1, c->y + 1, c->x + 2, c->y + 2, 0);	/* (rounded) */
			cv_fill(&DC, c->x + c->w - 2, c->y + 1, c->x + c->w - 1, c->y + 2, 0);
			if (c->def) {
				frame(c->x - 3, c->y - 3, c->x + c->w + 3, c->y + c->h + 3);
				frame(c->x - 2, c->y - 2, c->x + c->w + 2, c->y + c->h + 2);
			}
			str(c->x + (c->w - tw(l)) / 2, c->y + (c->h + 9) / 2, l);
			if (held == i)
				cv_fill(&DC, c->x + 1, c->y + 1, c->x + c->w - 1, c->y + c->h - 1, 2);
			break;
		case C_CHECK:
			frame(c->x, c->y + 1, c->x + 11, c->y + 12);
			if (c->val) {
				int k;

				for (k = 0; k < 9; k++) {
					cv_fill(&DC, c->x + 1 + k, c->y + 2 + k, c->x + 2 + k, c->y + 3 + k, 1);
					cv_fill(&DC, c->x + 9 - k, c->y + 2 + k, c->x + 10 - k, c->y + 3 + k, 1);
				}
			}
			str(c->x + 16, c->y + 11, l);
			break;
		case C_CYCLE: {
			int k;

			if (c->label)
				str(c->x - tw(c->label) - 6, c->y + 12, c->label);
			frame(c->x, c->y, c->x + c->w, c->y + c->h);
			cv_fill(&DC, c->x + 2, c->y + c->h, c->x + c->w + 1, c->y + c->h + 1, 1);
			cv_fill(&DC, c->x + c->w, c->y + 2, c->x + c->w + 1, c->y + c->h + 1, 1);
			str(c->x + 5, c->y + 12, c->opts[c->val]);
			for (k = 0; k < 4; k++)
				cv_fill(&DC, c->x + c->w - 11 + k, c->y + 7 + k, c->x + c->w - 4 - k, c->y + 8 + k, 1);
			break;
		}
		case C_FIELD: {
			int x0, x1, off = 0, cx;
			const struct face *f = dface(0);

			if (c->label)
				str(c->x - tw(c->label) - 6, c->y + 12, c->label);
			frame(c->x, c->y, c->x + c->w, c->y + c->h);
			/* (scrolled so the caret's in sight) */
			{
				int k, w = 0;

				for (k = 0; k < c->f.c; k++)
					w += face_adv(f, (u8)c->buf[k]);
				if (w > c->w - 10)
					off = w - (c->w - 10);
				cx = c->x + 4 + w - off;
			}
			{
				int sy0 = c->y + 1, sy1 = c->y + c->h - 1, k, x = c->x + 4 - off;

				for (k = 0; k < c->f.len; k++) {
					if (x >= c->x + 2 && x < c->x + c->w - 8)
						cv_glyph(&DC, f, x, c->y + 13, (u8)c->buf[k]);
					x += face_adv(f, (u8)c->buf[k]);
				}
				if (i == focus) {
					if (nf_sel(&c->f, &x0, &x1)) {
						int a = c->x + 4 - off, b2 = a;

						for (k = 0; k < x0; k++)
							a += face_adv(f, (u8)c->buf[k]);
						for (k = 0, b2 = c->x + 4 - off; k < x1; k++)
							b2 += face_adv(f, (u8)c->buf[k]);
						if (a < c->x + 2) a = c->x + 2;
						if (b2 > c->x + c->w - 2) b2 = c->x + c->w - 2;
						cv_fill(&DC, a, sy0 + 1, b2, sy1 - 1, 2);
					} else
						cv_fill(&DC, cx, sy0 + 2, cx + 1, sy1 - 2, 1);
				}
			}
			break;
		}
		case C_LIST: {
			int r;

			frame(c->x, c->y, c->x + c->w, c->y + c->h);
			for (r = 0; r < LROWS && ltop + r < nent; r++) {
				int y = c->y + 1 + r * LRH, e = ltop + r;

				if (ent[e].dir) {		/* a folder's mark */
					int fx = c->x + 6, fy = y + 3;

					cv_fill(&DC, fx, fy, fx + 4, fy + 1, 1);
					frame(fx, fy + 1, fx + 11, fy + 9);
				}
				str(c->x + 22, y + 11, ent[e].name);
				if (e == lsel)
					cv_fill(&DC, c->x + 1, y, c->x + c->w - 13, y + LRH, 2);
			}
			if (!nent)
				str(c->x + 22, c->y + 14, kind == DL_OPEN ? "(no documents here)" : "(an empty folder)");
			/* its scroll arrows */
			cv_fill(&DC, c->x + c->w - 13, c->y, c->x + c->w - 12, c->y + c->h, 1);
			for (r = 0; r < 4; r++) {
				int ax = c->x + c->w - 7;

				if (ltop > 0)
					cv_fill(&DC, ax - r, c->y + 4 + r, ax + 1 + r, c->y + 5 + r, 1);
				if (ltop + LROWS < nent)
					cv_fill(&DC, ax - r, c->y + c->h - 5 - r, ax + 1 + r, c->y + c->h - 4 - r, 1);
			}
			break;
		}
		}
	}
	nug_bits(dwin, 0, 0, DW, DH, (const unsigned short *)DC.bits, NUG_COPY);
}

/* ---- the dialogs ---- */

enum {
	B_OK = 1, B_CANCEL, B_DONT, B_FIND, B_REPL, B_REPLALL,
	F_NAME, F_FIND, F_REPL, F_LI, F_RI, F_FI, F_SB, F_SA, F_LS,
	F_MT, F_MB, F_ML, F_MR, F_HDR, F_FTR,
	K_CASE, Y_FMT, Y_PLACE, Y_PAPER, L_FILES, L_WHERE, L_MSG,
};

static const char *const fmt_names[] = { "Word (.docx)", "OpenDocument (.odt)", "Word 97-2003 (.doc)",
	"Rich Text (.rtf)", "Plain Text (.txt)", "Web Page (.html)" };
static const u8 fmt_ids[] = { FMT_DOCX, FMT_ODT, FMT_DOC, FMT_RTF, FMT_TXT, FMT_HTML };
static const char *const paper_names[] = { "US Letter", "US Legal", "A4", "A5" };
static const short paper_wh[4][2] = { { 612, 792 }, { 612, 1008 }, { 595, 842 }, { 420, 595 } };
static const char *place_names[6];
static char place_buf[6][40];
static char msg[160], msg2[160];

static int has_parent(void)
{
	if (here.mac)
		return here.dir[0] != 0;
	return strcmp(here.dir, "/") && here.dir[0];
}

static void fill_list(void)
{
	struct ctl *w = by_id(L_WHERE);

	nent = list_place(&here, ent, NENT - 1);
	if (has_parent()) {			/* "up a folder" first */
		memmove(ent + 1, ent, nent * sizeof(*ent));
		strcpy(ent[0].name, "(up a folder)");
		ent[0].dir = 2;
		nent++;
	}
	ltop = 0;
	lsel = -1;
	if (kind == DL_OPEN) {
		int i;

		for (i = 0; i < nent; i++)	/* (Return: the first document) */
			if (!ent[i].dir) {
				lsel = i;
				break;
			}
	}
	if (w)
		place_name(&here, w->text, 44);
}

static void go_up(void)
{
	int l = strlen(here.dir);

	if (here.mac) {
		here.dir[--l] = 0;			/* (its ':') */
		while (l && here.dir[l - 1] != ':')
			here.dir[--l] = 0;
	} else {
		char *s = strrchr(here.dir, '/');

		if (s == here.dir)
			strcpy(here.dir, "/");
		else if (s)
			*s = 0;
	}
	fill_list();
}

static void go_in(const char *name)
{
	int l = strlen(here.dir);

	if (l + strlen(name) + 2 >= sizeof(here.dir))
		return;
	if (here.mac)
		strcat(strcat(here.dir, name), ":");
	else {
		if (l && here.dir[l - 1] != '/')
			strcat(here.dir, "/");
		strcat(here.dir, name);
	}
	fill_list();
}

static int ok_button(int x, int y, const char *l)
{
	add(C_BUTTON, x, y, 76, 20, l, B_OK)->def = 1;
	return 0;
}

static void ints(char *s, int v)	/* (a number as text) */
{
	char t[12];
	int i = 0, neg = v < 0;

	if (neg)
		v = -v;
	do
		t[i++] = '0' + v % 10;
	while ((v /= 10));
	if (neg)
		*s++ = '-';
	while (i)
		*s++ = t[--i];
	*s = 0;
}

static void inches(char *s, int pt)	/* points as inches: "1.25" */
{
	int h = (pt * 100 + (pt >= 0 ? 36 : -36)) / 72, a = h < 0 ? -h : h;

	if (h < 0)
		*s++ = '-';
	ints(s, a / 100);
	s += strlen(s);
	*s++ = '.';
	*s++ = '0' + a / 10 % 10;
	*s++ = '0' + a % 10;
	*s = 0;
}

static int from_inches(const char *s)	/* "1.25", "1", ".5", "-0.25" */
{
	int neg = 0, w = 0, f = 0, fd = 1;

	while (*s == ' ')
		s++;
	if (*s == '-')
		neg = 1, s++;
	while (*s >= '0' && *s <= '9')
		w = w * 10 + *s++ - '0';
	if (*s == '.' || *s == ',')
		for (s++; *s >= '0' && *s <= '9'; s++)
			if (fd < 1000)
				f = f * 10 + *s - '0', fd *= 10;
	{
		int pt = w * 72 + (f * 72 + fd / 2) / fd;

		return neg ? -pt : pt;
	}
}

void dlg_open(int k)
{
	int y;

	if (dwin >= 0)
		dlg_close();
	kind = k;
	nc = 0;
	focus = held = -1;
	switch (k) {
	case DL_OPEN:
	case DL_SAVE: {
		int i;

		DW = 340, DH = k == DL_OPEN ? 196 : 250;
		npl = places(pls, 6);
		plcur = 0;
		for (i = 0; i < npl; i++) {
			place_name(&pls[i], place_buf[i], 40);
			if (pls[i].mac) {
				strcpy(place_buf[i], pls[i].vol);
				if (pls[i].mac && pls[i].drive[1] == '1')
					strcat(place_buf[i], " (drive 2)");
			} else if (!strcmp(pls[i].dir, "/tmp"))
				strcpy(place_buf[i], "RAM Disk (/tmp)");
			place_names[i] = place_buf[i];
			if (pls[i].mac == cur_place.mac && !strcmp(pls[i].drive, cur_place.drive) &&
			    (cur_place.mac || !strncmp(cur_place.dir, pls[i].dir, strlen(pls[i].dir))))
				plcur = i;
		}
		here = doc_name[0] && (cur_place.mac || cur_place.dir[0]) ? cur_place : pls[plcur];
		{
			struct ctl *c = add(C_CYCLE, 70, 8, 180, 18, "Disk:", Y_PLACE);

			c->opts = place_names;
			c->n = npl;
			c->val = plcur;
		}
		add(C_LABEL, 16, 30, 300, 14, "", L_WHERE);
		add(C_LIST, 16, 46, DW - 32, LROWS * LRH + 2, NULL, L_FILES);
		y = 46 + LROWS * LRH + 10;
		if (k == DL_SAVE) {
			struct ctl *c;
			int f;

			add(C_FIELD, 80, y, DW - 96, 18, "Save as:", F_NAME);
			c = add(C_CYCLE, 80, y + 26, 180, 18, "Format:", Y_FMT);
			c->opts = fmt_names;
			c->n = 6;
			for (f = 0; f < 6; f++)
				if (fmt_ids[f] == (doc_fmt >= 0 && fmt_can_write[doc_fmt] ? doc_fmt : FMT_DOCX))
					c->val = f;
			y += 58;
			{
				char nm[64];

				strcpy(nm, doc_name[0] ? doc_name : "Untitled.docx");
				if (!doc_name[0] || doc_fmt < 0 || !fmt_can_write[doc_fmt]) {
					char *d = strrchr(nm, '.');

					if (d)
						*d = 0;
					strcat(nm, ".");
					strcat(nm, fmt_ext[fmt_ids[c->val]]);
				}
				field_text(F_NAME, nm);
				/* (the name selected, not its extension) */
				{
					struct ctl *fc = by_id(F_NAME);
					char *d = strrchr(fc->buf, '.');

					fc->f.a = 0;
					fc->f.c = d ? d - fc->buf : fc->f.len;
				}
			}
		}
		ok_button(DW - 16 - 76, y, k == DL_OPEN ? "Open" : "Save");
		add(C_BUTTON, DW - 16 - 76 - 12 - 76, y, 76, 20, "Cancel", B_CANCEL);
		break;
	}
	case DL_ASK:
		DW = 340, DH = 90;
		strcpy(msg, "Save changes to \"");
		strcat(msg, doc_name[0] ? doc_name : "Untitled");
		strcat(msg, "\"?");
		add(C_LABEL, 20, 16, 300, 14, msg, 0);
		ok_button(DW - 16 - 76, 54, "Save");
		add(C_BUTTON, DW - 16 - 76 - 12 - 76, 54, 76, 20, "Cancel", B_CANCEL);
		add(C_BUTTON, 16, 54, 90, 20, "Don't Save", B_DONT);
		break;
	case DL_FIND:
		DW = 340, DH = 124;
		add(C_FIELD, 80, 12, DW - 96, 18, "Find:", F_FIND);
		add(C_FIELD, 80, 38, DW - 96, 18, "Replace:", F_REPL);
		add(C_CHECK, 80, 62, 120, 14, "Match case", K_CASE);
		add(C_BUTTON, 16, 90, 70, 20, "Replace", B_REPL);
		add(C_BUTTON, 96, 90, 86, 20, "Replace All", B_REPLALL);
		add(C_BUTTON, DW - 16 - 80, 90, 80, 20, "Find Next", B_FIND)->def = 1;
		break;
	case DL_PARA: {
		struct para *p = D->p[V.sb.p];
		char t[16];

		DW = 300, DH = 196;
		add(C_LABEL, 16, 8, 200, 14, "Indents (inches):", 0);
		add(C_FIELD, 100, 26, 60, 18, "Left:", F_LI);
		add(C_FIELD, 100, 50, 60, 18, "Right:", F_RI);
		add(C_FIELD, 100, 74, 60, 18, "First line:", F_FI);
		add(C_LABEL, 16, 98, 200, 14, "Spacing (points):", 0);
		add(C_FIELD, 100, 116, 60, 18, "Before:", F_SB);
		add(C_FIELD, 230, 116, 50, 18, "After:", F_SA);
		add(C_FIELD, 100, 140, 60, 18, "Lines (%):", F_LS);
		inches(t, p->a.li), field_text(F_LI, t);
		inches(t, p->a.ri), field_text(F_RI, t);
		inches(t, p->a.fi), field_text(F_FI, t);
		ints(t, p->a.sb), field_text(F_SB, t);
		ints(t, p->a.sa), field_text(F_SA, t);
		ints(t, p->a.ls), field_text(F_LS, t);
		ok_button(DW - 16 - 76, 168, "OK");
		add(C_BUTTON, DW - 16 - 76 - 12 - 76, 168, 76, 20, "Cancel", B_CANCEL);
		break;
	}
	case DL_PAGE: {
		struct ctl *c;
		char t[16];
		int i;

		DW = 300, DH = 170;
		c = add(C_CYCLE, 100, 10, 150, 18, "Paper:", Y_PAPER);
		c->opts = paper_names;
		c->n = 4;
		for (i = 0; i < 4; i++)
			if (paper_wh[i][0] == D->pw && paper_wh[i][1] == D->ph)
				c->val = i;
		add(C_LABEL, 16, 36, 200, 14, "Margins (inches):", 0);
		add(C_FIELD, 100, 54, 60, 18, "Top:", F_MT);
		add(C_FIELD, 230, 54, 50, 18, "Bottom:", F_MB);
		add(C_FIELD, 100, 80, 60, 18, "Left:", F_ML);
		add(C_FIELD, 230, 80, 50, 18, "Right:", F_MR);
		inches(t, D->mt), field_text(F_MT, t);
		inches(t, D->mb), field_text(F_MB, t);
		inches(t, D->ml), field_text(F_ML, t);
		inches(t, D->mr), field_text(F_MR, t);
		ok_button(DW - 16 - 76, 138, "OK");
		add(C_BUTTON, DW - 16 - 76 - 12 - 76, 138, 76, 20, "Cancel", B_CANCEL);
		break;
	}
	case DL_HDR: {
		char t[96];
		int i, n;

		DW = 360, DH = 120;
		add(C_FIELD, 80, 12, DW - 96, 18, "Header:", F_HDR);
		add(C_FIELD, 80, 38, DW - 96, 18, "Footer:", F_FTR);
		add(C_LABEL, 16, 62, 330, 14, "(# is the page number; centered on each page)", 0);
		for (i = 0; i < 2; i++) {
			struct para *hp = i ? D->ftr : D->hdr;

			n = 0;
			if (hp)
				for (; n < hp->n && n < 90; n++)
					t[n] = hp->t[n] == NW_PGNUM ? '#' : hp->t[n] == NW_LB ? ' ' : hp->t[n];
			t[n] = 0;
			field_text(i ? F_FTR : F_HDR, t);
		}
		ok_button(DW - 16 - 76, 88, "OK");
		add(C_BUTTON, DW - 16 - 76 - 12 - 76, 88, 76, 20, "Cancel", B_CANCEL);
		break;
	}
	case DL_INFO: {
		static char l[4][40];
		int i, k, ch = 0;

		count_words();
		for (i = 0; i < D->np; i++)
			for (k = 0; k < D->p[i]->n; k++)
				ch += D->p[i]->t[k] != NW_LB;
		DW = 220, DH = 130;
		strcpy(l[0], "Words: "), ints(l[0] + 7, words_n);
		strcpy(l[1], "Characters: "), ints(l[1] + 12, ch);
		strcpy(l[2], "Paragraphs: "), ints(l[2] + 12, D->np);
		strcpy(l[3], "Pages: "), ints(l[3] + 7, D->npages);
		for (i = 0; i < 4; i++)
			add(C_LABEL, 20, 12 + i * 18, 200, 14, l[i], 0);
		ok_button(DW - 16 - 76, 98, "OK");
		draw_status();
		break;
	}
	default:		/* DL_ALERT */
		DW = 340, DH = msg2[0] ? 106 : 90;
		add(C_LABEL, 20, 16, 300, 14, msg, L_MSG);
		if (msg2[0])
			add(C_LABEL, 20, 34, 300, 14, msg2, 0);
		ok_button(DW - 16 - 76, DH - 34, "OK");
		break;
	}
	nw_free(DC.bits);
	DC.w = DW, DC.h = DH;
	DC.stride = (DW + 15) / 16 * 2;
	DC.bits = nw_zalloc(DC.stride * DH);
	if (!DC.bits)
		return;
	dwin = nug_window(DW, DH, NUG_REDRAWS,
			  k == DL_OPEN ? "Open" : k == DL_SAVE ? "Save As" : k == DL_FIND ? "Find & Replace" :
			  k == DL_PARA ? "Paragraph" : k == DL_PAGE ? "Page Setup" : k == DL_HDR ? "Header & Footer" :
			  k == DL_INFO ? "Word Count" : "NugWrite");
	if (k == DL_OPEN || k == DL_SAVE)
		fill_list();
}

void dlg_close(void)
{
	if (dwin >= 0)
		nug_close(dwin);
	dwin = -1;
	nw_free(DC.bits);
	DC.bits = NULL;
}

void alert(const char *m)
{
	const char *s = m;
	int l = 0;

	/* (two lines, if it's long: at a space) */
	strncpy(msg, m, sizeof(msg) - 1);
	msg2[0] = 0;
	if (tw(msg) > 300) {
		for (l = strlen(msg) - 1; l > 0; l--)
			if (msg[l] == ' ') {
				msg[l] = 0;
				if (tw(msg) <= 300)
					break;
				msg[l] = ' ';
			}
		if (l > 0)
			strcpy(msg2, msg + l + 1), msg[l] = 0;
	}
	(void)s;
	nug_beep();
	dlg_open(DL_ALERT);
}

/* ---- "Save changes?" and what comes after ---- */

void do_after(int a)
{
	switch (a) {
	case AFTER_NEW: new_doc(); break;
	case AFTER_OPEN: dlg_open(DL_OPEN); break;
	case AFTER_QUIT:
		nug_close(win);
		_exit(0);
	}
}

void may_lose(int a)
{
	after_ask = AFTER_NONE;
	if (!D->dirty) {
		do_after(a);
		return;
	}
	after_ask = a;		/* (what comes after "Save changes?", and its save) */
	dlg_open(DL_ASK);
}

/* ---- find and replace ---- */

static char find_s[96], repl_s[96];
static int find_case;

static int same(int a, int b)
{
	if (find_case)
		return a == b;
	if (a >= 'A' && a <= 'Z') a += 32;
	if (b >= 'A' && b <= 'Z') b += 32;
	if (a >= 0xC0 && a <= 0xDE && a != 0xD7) a += 32;
	if (b >= 0xC0 && b <= 0xDE && b != 0xD7) b += 32;
	return a == b;
}

static int match_at(struct para *p, int o, const u8 *s, int n)
{
	int k;

	if (o + n > p->n)
		return 0;
	for (k = 0; k < n; k++)
		if (!same(p->t[o + k], s[k]))
			return 0;
	return 1;
}

/* the next match from the selection's end on (round from the start) */
static int find_from(struct pos from, struct pos *a, struct pos *b)
{
	int n = strlen(find_s), pi, o, pass;

	if (!n)
		return 0;
	for (pass = 0; pass < 2; pass++)
		for (pi = pass ? 0 : from.p; pi < D->np && (!pass || pi <= from.p); pi++) {
			struct para *p = D->p[pi];

			for (o = pi == from.p && !pass ? from.o : 0; o + n <= p->n; o++)
				if (match_at(p, o, (const u8 *)find_s, n)) {
					a->p = b->p = pi;
					a->o = o, b->o = o + n;
					return 1;
				}
		}
	return 0;
}

static void read_find_fields(void)
{
	if (dwin >= 0 && kind == DL_FIND) {
		strcpy(find_s, field_of(F_FIND));
		strcpy(repl_s, field_of(F_REPL));
		find_case = by_id(K_CASE)->val;
	}
}

void find_next(int from_dialog)
{
	struct pos a = V.sa, b = V.sb, ma, mb;

	(void)from_dialog;
	read_find_fields();
	sel_order(&a, &b);
	if (!find_s[0]) {
		dlg_open(DL_FIND);
		return;
	}
	if (find_from(b, &ma, &mb)) {
		V.sa = ma;
		set_caret(ma, 0);
		V.sa = ma;
		set_caret(mb, 1);
	} else
		nug_beep();
}

static int sel_matches(void)
{
	struct pos a = V.sa, b = V.sb;
	int n = strlen(find_s);

	sel_order(&a, &b);
	return a.p == b.p && b.o - a.o == n && n && match_at(D->p[a.p], a.o, (const u8 *)find_s, n);
}

static void replace_one(void)
{
	read_find_fields();
	if (!sel_matches()) {
		find_next(1);
		return;
	}
	{
		struct pos a = V.sa, b = V.sb;
		struct run r;
		int n = strlen(repl_s);

		sel_order(&a, &b);
		r = *run_at(D->p[a.p], a.o + 1);
		undo_mark(a.p, a.p, 0);
		doc_delete(D, a, b);
		if (n)
			doc_insert(D, a, (const u8 *)repl_s, n, &r);
		undo_end();
		lay_doc(D);
		changed_from(a.p, 1);
		b = a;
		b.o += n;
		V.sa = V.sb = b;
		D->dirty = 1;
		words_dirty = 1;
		set_caret(b, 0);
	}
	find_next(1);
}

static void replace_all(void)
{
	struct pos at = { 0, 0 }, a, b;
	int count = 0, n, ln;

	read_find_fields();
	n = strlen(repl_s);
	ln = strlen(find_s);
	if (!ln)
		return;
	undo_mark(0, D->np - 1, 0);
	for (;;) {
		struct para *p;
		int o, found = 0;

		for (; at.p < D->np && !found; at.p++, at.o = 0) {
			p = D->p[at.p];
			for (o = at.o; o + ln <= p->n; o++)
				if (match_at(p, o, (const u8 *)find_s, ln)) {
					found = 1;
					break;
				}
			if (found)
				break;
		}
		if (!found)
			break;
		a.p = b.p = at.p;
		a.o = o, b.o = o + ln;
		{
			struct run r = *run_at(D->p[a.p], a.o + 1);

			doc_delete(D, a, b);
			if (n && doc_insert(D, a, (const u8 *)repl_s, n, &r) < 0)
				break;
		}
		at.o = o + n;
		count++;
	}
	undo_end();
	D->dirty = 1;
	words_dirty = 1;
	view_all();
	set_caret(V.sb.p < D->np ? V.sb : at, 0);
	{
		char m[60] = "Replaced ";

		ints(m + 9, count);
		strcat(m, count == 1 ? " time." : " times.");
		dlg_close();
		strcpy(msg, m);
		msg2[0] = 0;
		dlg_open(DL_ALERT);
	}
}

/* ---- the buttons ---- */

static void ok(void)
{
	switch (kind) {
	case DL_OPEN: {
		if (lsel < 0 || lsel >= nent)
			return;
		if (ent[lsel].dir) {
			if (ent[lsel].dir == 2)
				go_up();
			else
				go_in(ent[lsel].name);
			draw();
			return;
		}
		{
			struct place p = here;
			char name[40];

			strcpy(name, ent[lsel].name);
			dlg_close();
			open_named(&p, name);
		}
		return;
	}
	case DL_SAVE: {
		struct place p = here;
		char name[96];
		int f = fmt_ids[by_id(Y_FMT)->val];

		strcpy(name, field_of(F_NAME));
		if (!name[0]) {
			nug_beep();
			return;
		}
		if (!strchr(name, '.')) {
			strcat(name, ".");
			strcat(name, fmt_ext[f]);
		}
		if (lsel >= 0 && lsel < nent && ent[lsel].dir) {	/* (a folder chosen: into it) */
			if (ent[lsel].dir == 2)
				go_up();
			else
				go_in(ent[lsel].name);
			lsel = -1;
			draw();
			return;
		}
		dlg_close();
		if (save_doc(&p, name, f) == 0 && after_ask != AFTER_NONE) {
			int a = after_ask;

			after_ask = AFTER_NONE;
			do_after(a);
		}
		return;
	}
	case DL_ASK:
		dlg_close();
		if (doc_fmt >= 0 && fmt_can_write[doc_fmt] && doc_name[0]) {
			if (save_doc(&cur_place, doc_name, doc_fmt) == 0)
				do_after(after_ask);
		} else
			dlg_open(DL_SAVE);	/* (after_ask kept: on after it's saved) */
		return;
	case DL_FIND:
		find_next(1);
		return;
	case DL_PARA: {
		int li = from_inches(field_of(F_LI)), ri = from_inches(field_of(F_RI));
		int fi = from_inches(field_of(F_FI)), sb = nw_atoi(field_of(F_SB), -1);
		int sa = nw_atoi(field_of(F_SA), -1), ls = nw_atoi(field_of(F_LS), -1);

		dlg_close();
		if (sb < 0) sb = 0;
		if (sb > 255) sb = 255;
		if (sa < 0) sa = 0;
		if (sa > 255) sa = 255;
		if (ls < 50) ls = 50;
		if (ls > 400) ls = 400;
		if (li < -D->ml) li = -D->ml;
		apply_para(PA_LI, li);
		apply_para(PA_RI, ri);
		apply_para(PA_FI, fi);
		apply_para(PA_SB, sb);
		apply_para(PA_SA, sa);
		apply_para(PA_SPACING, ls);
		return;
	}
	case DL_PAGE: {
		int p = by_id(Y_PAPER)->val, i;
		int mt = from_inches(field_of(F_MT)), mb = from_inches(field_of(F_MB));
		int ml = from_inches(field_of(F_ML)), mr = from_inches(field_of(F_MR));

		dlg_close();
		if (ml + mr > paper_wh[p][0] - 72 || mt + mb > paper_wh[p][1] - 72 || ml < 0 || mr < 0 ||
		    mt < 0 || mb < 0) {
			alert("Those margins leave too little room on the page.");
			return;
		}
		D->pw = paper_wh[p][0], D->ph = paper_wh[p][1];
		D->mt = mt, D->mb = mb, D->ml = ml, D->mr = mr;
		for (i = 0; i < D->np; i++)
			D->p[i]->laid = 0;
		D->laid_from = 0;
		D->npages = 0;
		D->dirty = 1;
		view_resize();
		view_all();
		draw_chrome();
		return;
	}
	case DL_HDR: {
		int i;

		for (i = 0; i < 2; i++) {
			const char *s = field_of(i ? F_FTR : F_HDR);
			struct para **slot = i ? &D->ftr : &D->hdr, *p;
			struct run r;
			int k;

			para_free(*slot);
			*slot = NULL;
			if (!s[0])
				continue;
			p = para_new();
			if (!p)
				break;
			style_run(ST_NORMAL, &r, D);
			r.size = 20;
			p->a.align = AL_CENTER;
			p->a.ls = 100;
			for (k = 0; s[k]; k++) {
				u8 c = s[k] == '#' ? NW_PGNUM : (u8)s[k];

				para_append(p, &c, 1, &r);
			}
			*slot = p;
		}
		dlg_close();
		D->dirty = 1;
		view_all();
		return;
	}
	default:
		dlg_close();
		return;
	}
}

static void button(int id)
{
	switch (id) {
	case B_OK: ok(); break;
	case B_CANCEL:
		after_ask = AFTER_NONE;
		dlg_close();
		break;
	case B_DONT: {
		int a = after_ask;

		dlg_close();
		D->dirty = 0;
		do_after(a);
		break;
	}
	case B_FIND: find_next(1); break;
	case B_REPL: replace_one(); break;
	case B_REPLALL: replace_all(); break;
	}
}

static int hit(int x, int y)
{
	int i;

	for (i = 0; i < nc; i++)
		if (x >= C[i].x && x < C[i].x + C[i].w + (C[i].type == C_CHECK ? 100 : 0) &&
		    y >= C[i].y && y < C[i].y + C[i].h)
			return i;
	return -1;
}

static int field_index(struct ctl *c, int x)
{
	const struct face *f = dface(0);
	int k, w = c->x + 4;

	for (k = 0; k < c->f.len; k++) {
		int a = face_adv(f, (u8)c->buf[k]);

		if (w + a / 2 > x)
			break;
		w += a;
	}
	return k;
}

void dlg_event(struct nug_event *e)
{
	static int pressed = -1;
	int i;

	if (dwin < 0)
		return;
	switch (e->type) {
	case NUG_EXPOSE:
		draw();
		break;
	case NUG_CLOSED:
		dwin = -1;
		dlg_close();
		break;
	case NUG_MENU:
		if (focus >= 0) {
			struct ctl *c = &C[focus];

			if (e->x == NUG_MCOPY) nf_copy(&c->f);
			else if (e->x == NUG_MCUT) nf_cut(&c->f);
			else if (e->x == NUG_MPASTE) nf_paste(&c->f);
			draw();
		}
		break;
	case NUG_KEY: {
		int used, k0 = (u8)e->key[0];

		if (k0 == 13 || k0 == 3) {
			for (i = 0; i < nc; i++)
				if (C[i].def)
					button(C[i].id);
			return;
		}
		if (k0 == 27 && e->n == 1) {
			if (kind != DL_ALERT && kind != DL_INFO)
				button(B_CANCEL);
			else
				button(B_OK);
			return;
		}
		if (k0 == '\t') {		/* the next field */
			int j;

			for (j = 1; j <= nc; j++) {
				int n = ((focus < 0 ? 0 : focus) + j) % nc;

				if (C[n].type == C_FIELD) {
					focus = n;
					C[n].f.a = 0;
					C[n].f.c = C[n].f.len;
					break;
				}
			}
			draw();
			return;
		}
		if ((kind == DL_OPEN || kind == DL_SAVE) && k0 == 27 && e->n >= 3 &&
		    (e->key[2] == 'A' || e->key[2] == 'B') && (kind == DL_OPEN || focus < 0)) {
			lsel += e->key[2] == 'A' ? -1 : 1;
			if (lsel < 0) lsel = 0;
			if (lsel >= nent) lsel = nent - 1;
			if (lsel < ltop) ltop = lsel;
			if (lsel >= ltop + LROWS) ltop = lsel - LROWS + 1;
			draw();
			return;
		}
		if (kind == DL_OPEN && e->n == 1 && (k0 == 'w' || k0 == 's' || k0 == 'W' || k0 == 'S')) {
			lsel += k0 == 'w' || k0 == 'W' ? -1 : 1;	/* (no arrows: W and S) */
			if (lsel < 0) lsel = 0;
			if (lsel >= nent) lsel = nent - 1;
			if (lsel < ltop) ltop = lsel;
			if (lsel >= ltop + LROWS) ltop = lsel - LROWS + 1;
			draw();
			return;
		}
		if (focus >= 0) {
			struct ctl *c = &C[focus];
			const char *k = e->key;
			int left = e->n;

			while (left > 0) {		/* (several keys at once: each) */
				used = 0;
				nf_key(&c->f, k, left, &used);
				if (used <= 0)
					break;
				k += used, left -= used;
			}
			draw();
		}
		break;
	}
	case NUG_DOWN:
		i = hit(e->x, e->y);
		pressed = i;
		if (i < 0)
			break;
		switch (C[i].type) {
		case C_BUTTON:
			held = i;
			draw();
			break;
		case C_CHECK:
			C[i].val = !C[i].val;
			draw();
			break;
		case C_CYCLE: {
			int c = popup_on(dwin, C[i].x, C[i].y + C[i].h, C[i].w + 20, C[i].opts, C[i].n, C[i].val, DW, DH);

			if (c >= 0 && c != C[i].val) {
				C[i].val = c;
				if (C[i].id == Y_PLACE) {
					here = pls[c];
					fill_list();
				}
				if (C[i].id == Y_FMT) {	/* (the name's extension follows) */
					struct ctl *f = by_id(F_NAME);
					char nm[96], *d;

					strcpy(nm, f->buf);
					d = strrchr(nm, '.');
					if (d)
						*d = 0;
					strcat(nm, ".");
					strcat(nm, fmt_ext[fmt_ids[c]]);
					nf_set(&f->f, nm);
				}
			}
			draw();
			break;
		}
		case C_FIELD:
			focus = i;
			nf_down(&C[i].f, field_index(&C[i], e->x), e->clicks);
			draw();
			break;
		case C_LIST: {
			struct ctl *c = &C[i];
			int r = (e->y - c->y - 1) / LRH;

			if (e->x >= c->x + c->w - 13) {		/* its arrows */
				if (e->y < c->y + c->h / 2) {
					if (ltop > 0)
						ltop -= LROWS - 1;
				} else if (ltop + LROWS < nent)
					ltop += LROWS - 1;
				if (ltop < 0)
					ltop = 0;
				draw();
				break;
			}
			if (ltop + r < nent && r >= 0 && r < LROWS) {
				lsel = ltop + r;
				if (kind == DL_SAVE && !ent[lsel].dir) {
					nf_set(&by_id(F_NAME)->f, ent[lsel].name);
				}
				if (e->clicks >= 2) {
					draw();
					ok();
					return;
				}
			}
			draw();
			break;
		}
		}
		break;
	case NUG_DRAG:
		if (pressed >= 0 && C[pressed].type == C_FIELD) {
			nf_drag(&C[pressed].f, field_index(&C[pressed], e->x));
			draw();
		} else if (pressed >= 0 && C[pressed].type == C_BUTTON) {
			int was = held;

			held = hit(e->x, e->y) == pressed ? pressed : -1;
			if (held != was)
				draw();
		}
		break;
	case NUG_UP:
		if (pressed >= 0 && C[pressed].type == C_BUTTON && hit(e->x, e->y) == pressed) {
			held = -1;
			draw();
			pressed = -1;
			button(C[i = hit(e->x, e->y)].id);
			return;
		}
		if (held >= 0) {
			held = -1;
			draw();
		}
		pressed = -1;
		break;
	}
}
