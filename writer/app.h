/*
 * NugWrite, the app: what its parts share (app.c the events, editing,
 * menus and undo; view.c the window's drawing -- the toolbar, the ruler,
 * the page view, the scroll bar, the status line, pop-ups; dlg.c the
 * dialogs; files.c opening and saving, on any disk).
 */
#ifndef NW_APP_H
#define NW_APP_H

#include "nw.h"
#include "nugapp.h"

/* the window's parts (its own coordinates) */
#define TB_H	22		/* the toolbar */
#define RU_H	16		/* the ruler */
#define ST_H	14		/* the status line */
#define SB_W	16		/* the scroll bar */
#define VIEW_Y	(TB_H + RU_H)

extern int win, W, H;		/* the window, its size */
extern int vw, vh;		/* the page view's */
extern struct doc *D;
extern struct view V;
extern struct canvas CV;
extern struct run typing;	/* the looks the next typed character gets */
extern int typing_set;		/* (set by a menu, the caret not moved since) */
extern char doc_name[64];	/* shown in the title */
extern int doc_fmt;		/* its format (-1: new) */
extern int lisa;		/* (the Lisa's screen: its pixels are tall) */

/* view.c */
void view_init(void);
int view_resize(void);		/* the canvas for the window's size: 0, -1 no memory */
void view_all(void);		/* everything drawn again */
void view_rows(int y0, int y1);	/* the document's rows y0..y1, drawn and sent */
void view_flush(void);		/* what's marked, drawn and sent */
void view_mark(int y0, int y1);	/* (the document's rows) */
void view_mark_para(int p0, int p1, int to_end);
void view_scroll_to(int vy);
void view_caret_shown(void);	/* scrolled to keep the caret in sight */
void draw_toolbar(void);
void draw_ruler(void);
void draw_status(void);
void draw_scrollbar(void);
void draw_chrome(void);		/* all but the page view */
void expose(int x0, int y0, int x1, int y1);
int toolbar_click(int x, int y);	/* 1: it was the toolbar's */
int ruler_click(int x, int y);
int scrollbar_click(int x, int y, int clicks);
void scrollbar_drag(int x, int y);
void scrollbar_up(void);
void scrollbar_repeat(void);
int ruler_dragging(void);
void ruler_drag(int x);
void ruler_up(void);
struct run *cur_look(void);
int popup(int x, int y, int w, const char *const *items, int n, int cur);	/* the one chosen, -1 */
int popup_on(int wnd, int x, int y, int w, const char *const *items, int n, int cur, int mw, int mh);
void pointer_areas(void);
extern int sb_held;
extern int words_n, words_dirty;
void count_words(void);

/* app.c */
void sel_order(struct pos *a, struct pos *b);
int has_sel(void);
void set_caret(struct pos p, int extend);
void changed_from(int p0, int to_end);	/* laid out again, drawn */
void apply_char(int what, int mask, int val);
void apply_para(int what, int val);
void apply_style(int st);
void menus_now(void);
void title_now(void);
void new_doc(void);
int load_doc(struct doc *d, const char *name, int fmt);
void undo_mark(int p0, int p1, int typing_kind);
void undo_clear(void);
void undo_end(void);
enum { PA_ALIGN, PA_LIST, PA_INDENT, PA_SPACING, PA_LI, PA_RI, PA_FI, PA_SB, PA_SA, PA_BREAK };

/* dlg.c */
extern int dwin;
void dlg_event(struct nug_event *e);
void dlg_open(int kind);
void dlg_close(void);
void alert(const char *msg);
enum { DL_OPEN, DL_SAVE, DL_ASK, DL_FIND, DL_PARA, DL_PAGE, DL_INFO, DL_ALERT, DL_HDR };
extern int after_ask;		/* what a "Save changes?" goes on to */
enum { AFTER_NONE, AFTER_NEW, AFTER_OPEN, AFTER_QUIT, AFTER_OPEN_PATH };
void may_lose(int after);
void do_after(int after);
void find_next(int from_dialog);

/* files.c */
struct place {			/* a folder: a Unix one, or a Mac disk's */
	int mac;		/* 0 Unix; 1 a Mac disk's ("@0", "@1") */
	char drive[4];		/* "@0" */
	char vol[32];		/* its volume's name */
	char dir[160];		/* Unix: a path; Mac: "Folder:Sub:" */
};
extern struct place cur_place;	/* the document's */
struct fentry { char name[40]; u8 dir; };
int list_place(struct place *pl, struct fentry *out, int max);
int read_file(struct place *pl, const char *name, u8 **data, unsigned *n);
int write_file(struct place *pl, const char *name, const u8 *data, unsigned n);
int open_path(const char *arg);
int open_named(struct place *pl, const char *name);	/* argv's: a path, or "Disk:Folder:name" */
int save_doc(struct place *pl, const char *name, int fmt);
int places(struct place *out, int max);	/* the disks to choose from */
void place_name(struct place *pl, char *out, int max);

#endif
