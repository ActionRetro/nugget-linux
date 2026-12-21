/*
 * NugWrite: a word processor for Nugget Linux, on the desktop's SDK
 * (nugapp.h), for the Plus, the Lisa and the 68030/68040 Macs alike.
 *
 * nw.h: what its parts share -- memory, buffers, text's encoding, zip and
 * XML reading, the document and its layout, the fonts, the formats.
 * Everything here but nugwrite.c (the app) builds on a host too
 * (host/nwtest.c: documents read, laid out, drawn and written there).
 *
 * Text is kept a byte a character, Windows-1252 (Latin-1 and the curly
 * quotes, dashes, the bullet and the euro), as the fonts have it; the
 * formats' UTF-8 is converted on the way in and out (what 1252 hasn't got
 * becomes '?'). In the text: '\t' a tab, NW_LB a line break inside a
 * paragraph, NW_PGNUM a page number (headers and footers).
 */
#ifndef NW_H
#define NW_H

#include <string.h>

typedef unsigned char u8;
typedef signed char s8;
typedef unsigned short u16;
typedef short s16;
typedef unsigned int u32;
typedef int s32;

#define NW_LB		0x0B	/* a line break within a paragraph */
#define NW_PGNUM	0x01	/* the page's number */
#define NW_PGCNT	0x02	/* the number of pages */

/* ---- memory (heap.c): arenas of the app's own (mmap), no malloc ---- */

void *nw_alloc(unsigned n);		/* NULL, nw_oom set, if there's none */
void *nw_zalloc(unsigned n);
void *nw_realloc(void *p, unsigned n);
void nw_free(void *p);
unsigned nw_heap_free(void);		/* free bytes in the arenas */
extern int nw_oom;

/* ---- a growing buffer (formats' output, clipboards) ---- */

struct buf { u8 *p; unsigned n, cap; };
void b_put(struct buf *b, const void *s, unsigned n);
void b_putc(struct buf *b, int c);
void b_puts(struct buf *b, const char *s);
void b_num(struct buf *b, int v);
void b_free(struct buf *b);
void b_utf8(struct buf *b, int cp);	/* a 1252 character as UTF-8 */
void b_xml(struct buf *b, const u8 *s, int n);	/* ...escaped for XML */

/* ---- text's encoding (text.c) ---- */

int cp_from_uni(unsigned u);		/* 1252, or -1 */
unsigned cp_to_uni(int c);
unsigned utf8_get(const u8 **p, const u8 *end);	/* one character */
int nw_atoi(const char *s, int n);	/* (n -1: to the first non-digit) */
int nw_strncasecmp(const char *a, const char *b, int n);

/* ---- deflate's inflate, zip (zip.c) ---- */

int nw_inflate(const u8 *src, unsigned slen, u8 *dst, unsigned dlen);	/* bytes out, -1 bad */
u32 nw_crc32(u32 crc, const u8 *p, unsigned n);
/* a member of a zip in memory, inflated: allocated, a 0 after it (NULL: none) */
u8 *zip_get(const u8 *zip, unsigned zlen, const char *name, unsigned *len);
/* a zip written to a buffer: members stored (Word and LibreOffice read
 * them so), up to ZIPW_MAX */
#define ZIPW_MAX 16
struct zipw {
	struct buf out;
	int n;
	struct { const char *name; u32 crc, size, off; } e[ZIPW_MAX];
};
void zipw_add(struct zipw *z, const char *name, const u8 *data, unsigned n);
void zipw_end(struct zipw *z);		/* the central directory: z->out is the file */

/* ---- XML, pulled (xml.c) ---- */

enum { X_EOF, X_OPEN, X_CLOSE, X_TEXT };
struct xml {
	const char *p, *end;
	int type, empty;	/* (empty: <a/>, an X_CLOSE comes next) */
	const char *name;	/* X_OPEN, X_CLOSE: its name, prefix and all */
	int nlen;
	const char *attrs;	/* X_OPEN: its attributes' text */
	int alen;
	const char *text;	/* X_TEXT: raw, entities and all */
	int tlen;
	int depth;
};
void xml_init(struct xml *x, const char *s, unsigned n);
int xml_next(struct xml *x);
int xml_is(struct xml *x, const char *name);	/* X_OPEN/X_CLOSE named so */
/* an attribute's raw value (and its length), or NULL */
const char *xml_attr(struct xml *x, const char *name, int *len);
int xml_attr_int(struct xml *x, const char *name, int dflt);
/* raw XML text (entities, UTF-8) decoded to 1252, into out (n at most): its length */
int xml_decode(const char *s, int n, u8 *out, int max);
void xml_skip(struct xml *x);		/* past the element just opened */

/* ---- the document (doc.c) ---- */

enum { RF_B = 1, RF_I = 2, RF_U = 4, RF_S = 8, RF_SUP = 16, RF_SUB = 32 };
struct run {
	u16 len;
	u8 font;		/* the document's font table */
	u8 size;		/* half-points (24: 12 point) */
	u8 flags;		/* RF_ */
	u8 color;		/* the document's colors (0: automatic, black) */
};

enum { AL_LEFT, AL_CENTER, AL_RIGHT, AL_JUST };
enum { LI_NONE, LI_BULLET, LI_NUMBER };
enum { PF_PAGEBRK = 1, PF_KEEPNEXT = 2 };
/* the styles NugWrite knows (others are read as Normal, their looks kept
 * as the text's own) */
enum { ST_NORMAL, ST_TITLE, ST_SUBTITLE, ST_H1, ST_H2, ST_H3, ST_QUOTE, ST_CODE, ST_N };
extern const char *const st_name[ST_N];

struct pattr {
	u8 style, align, list, level;
	s16 li, ri, fi;		/* indents (points): left, right, the first line's */
	u8 sb, sa;		/* space before and after (points) */
	u16 ls;			/* line spacing, percent */
	u8 flags;		/* PF_ */
	u8 tabn;		/* tab stops of its own */
	s16 tab[6];		/* (points from the left indent... from the margin) */
};

struct line {
	u16 s, e;		/* its characters */
	s16 x;			/* its left, from the page's left edge */
	u16 w;			/* its text's width */
	u8 asc, desc;		/* its tallest */
	u8 nsp;			/* spaces, to justify */
	u8 last;		/* the paragraph's last line */
	int y;			/* its top, in the document (pages stacked) */
	u16 h;			/* its height, spacing and all */
};

struct para {
	u8 *t;
	u16 n, cap;
	struct run *r;
	u16 nr, rcap;
	struct pattr a;
	/* the layout's */
	struct line *ln;
	u16 nln, lcap;
	u8 laid;		/* its lines are its text's */
	u8 num;			/* a numbered list: its number */
};

#define NW_NFONT 16
#define NW_NCOLOR 16
struct doc {
	struct para **p;
	int np, pcap;
	char fname[NW_NFONT][32];	/* fonts, by name (as the file had them) */
	int nf;
	u8 ffam[NW_NFONT];		/* (each's family, found once: 0 not yet, else 1 + it) */
	u32 color[NW_NCOLOR];		/* 0xRRGGBB; [0] automatic */
	int ncolor;
	/* the page (points) */
	int pw, ph, ml, mr, mt, mb;
	/* the header and footer: a paragraph each, or none */
	struct para *hdr, *ftr;
	/* the layout's */
	int npages;
	int laid_from;			/* paragraphs from here need placing */
	int dirty;
};

struct pos { int p, o; };

struct doc *doc_new(void);
void doc_free(struct doc *d);
struct para *para_new(void);
void para_free(struct para *p);
int doc_insert_para(struct doc *d, int at, struct para *p);	/* 0, -1 no memory */
void doc_remove_para(struct doc *d, int at);
int doc_font(struct doc *d, const char *name, int n);	/* its index, added if new */
int doc_color(struct doc *d, u32 rgb);
/* text added at the end of a paragraph (importing), in a run like r */
int para_append(struct para *p, const u8 *s, int n, const struct run *r);
struct run *run_at(struct para *p, int o);	/* the run that typing at o continues */
int para_runs_ok(struct para *p);		/* the runs' lengths add up */
void para_merge_runs(struct para *p);

/* editing (each relays what it changed) */
int doc_insert(struct doc *d, struct pos at, const u8 *s, int n, const struct run *as);
int doc_delete(struct doc *d, struct pos a, struct pos b);	/* a before b */
int doc_split(struct doc *d, struct pos at);	/* Return */
enum { CA_FLAGS, CA_FONT, CA_SIZE, CA_COLOR };
int doc_set_char(struct doc *d, struct pos a, struct pos b, int what, int mask, int val);
void doc_set_style(struct doc *d, int p, int style);	/* the paragraph's, and its text's looks */
void style_run(int style, struct run *r, struct doc *d);
void style_pattr(int style, struct pattr *a);
int pos_cmp(struct pos a, struct pos b);
/* a copy of paragraphs a..b's text from pa..pb, as paragraphs of their own
 * (the clipboard's, undo's) */
struct doc *doc_copy(struct doc *d, struct pos a, struct pos b);
int doc_paste(struct doc *d, struct pos at, struct doc *c, struct pos *end);
void para_touch(struct doc *d, int p);		/* to lay out again */

/* ---- fonts (fonts.c) ---- */

struct nwface_z {			/* (mkfonts.py's: deflated) */
	u8 fam, style, size, asc, desc;
	unsigned raw, zlen;
	const u8 *z;
};
struct glyph { u16 off; u8 adv; s8 xo, yo; u8 w, h; };
struct face {
	u8 fam, style, size, asc, desc, scale;	/* (scale 2: drawn doubled) */
	const struct glyph *g;	/* [c - 32] */
	const u8 *rows;
};
enum { FAM_TIMES, FAM_HELV, FAM_COUR, FAM_NCEN };
int fam_of_name(const char *name);
/* the face that shows a run (family by its font's name, its size the
 * nearest the fonts have, doubled past their biggest) */
const struct face *face_for(struct doc *d, const struct run *r);
const struct face *face_get(int fam, int style, int px);
int face_adv(const struct face *f, int c);
extern const char *const *fam_name;	/* the build's families (4 on: outline ones) */
extern int fam_n;
extern unsigned fam_have;		/* (a bit a family the build has) */
const char *fam_real(int fam);		/* the font name a family is saved as */

/* ---- the layout (layout.c) ---- */

#define PAGE_GAP 12		/* between pages, and above the first */
#define TAB_DEFAULT 36		/* every half inch */
int lay_para(struct doc *d, int i);	/* lines from its text; 0, -1 no memory */
void lay_doc(struct doc *d);		/* what's not laid out, and pages placed */
int page_top(struct doc *d, int pg);	/* in the document's rows */
int doc_height(struct doc *d);
int line_of(struct para *p, int o);	/* the line o's on */
int line_x_of(struct doc *d, struct para *p, int l, int o);	/* o's x on line l */
int line_o_at(struct doc *d, struct para *p, int l, int x);	/* the character nearest x */
struct pos pos_at(struct doc *d, int x, int y);	/* nearest a point in the document */
int para_at_y(struct doc *d, int y);
int line_page(struct doc *d, int y);
void lay_mark(struct doc *d, int p);	/* paragraph p changed */
/* how one character draws (a run's face, the justified spaces): x by it */
struct lwalk {
	struct doc *d;
	struct para *p;
	struct line *l;
	int i, ri, rend;	/* character, run, the run's end */
	int x;			/* in 1/16ths of a pixel (justified spaces) */
	int extra;		/* each space's extra, 1/16ths */
	const struct face *f;
	const struct run *r;
};
void lw_start(struct lwalk *w, struct doc *d, struct para *p, struct line *l);
int lw_adv(struct lwalk *w, int c);	/* (1/16ths) */
void lw_step(struct lwalk *w);
int list_label(struct doc *d, int i, u8 *out);	/* "1." or the bullet */

/* ---- drawing (render.c), into a 1-bit picture: 1 black ---- */

struct canvas { u8 *bits; int w, h, stride; };
void cv_fill(struct canvas *c, int x0, int y0, int x1, int y1, int how);	/* 0 white 1 black 2 xor 3 gray */
int cv_glyph(struct canvas *c, const struct face *f, int x, int y, int ch);	/* y the baseline */
void cv_text(struct canvas *c, const struct face *f, int x, int y, const u8 *s, int n);
/* the document from (vx, vy) on, rows y0..y1 of the canvas */
struct view {
	int vx, vy;			/* the canvas's 0, 0 in the document */
	struct pos sa, sb;		/* the selection (sa == sb: the caret) */
	int caret_on;
	int zoom;			/* (100: as the page is, 72 dpi) */
};
void draw_doc(struct canvas *c, struct doc *d, struct view *v, int y0, int y1);
int caret_xy(struct doc *d, struct pos p, int *x, int *y, int *h);	/* in the document */

/* ---- formats ---- */

enum { FMT_TXT, FMT_RTF, FMT_DOCX, FMT_ODT, FMT_DOC, FMT_HTML, FMT_WRI, FMT_N };
extern const char *const fmt_ext[FMT_N];
extern const char *const fmt_title[FMT_N];
extern const u8 fmt_can_write[FMT_N];
int fmt_guess(const u8 *data, unsigned n, const char *name);
/* read a file's bytes as a document: NULL with err set */
struct doc *fmt_read(int fmt, const u8 *data, unsigned n, const char **err);
int fmt_write(int fmt, struct doc *d, struct buf *out);
struct doc *read_txt(const u8 *s, unsigned n);
struct doc *read_rtf(const u8 *s, unsigned n);
struct doc *read_docx(const u8 *s, unsigned n, const char **err);
struct doc *read_odt(const u8 *s, unsigned n, const char **err);
struct doc *read_doc(const u8 *s, unsigned n, const char **err);
struct doc *read_html(const u8 *s, unsigned n);
int write_txt(struct doc *d, struct buf *o);
int write_rtf(struct doc *d, struct buf *o);
int write_docx(struct doc *d, struct buf *o);
int write_odt(struct doc *d, struct buf *o);
int write_html(struct doc *d, struct buf *o);
int write_doc(struct doc *d, struct buf *o);
/* (the importers' common work) */
struct para *imp_para(struct doc *d);	/* a new paragraph at the end */
void imp_finish(struct doc *d);		/* no empty document; runs merged */

#endif
