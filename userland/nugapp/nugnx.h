/*
 * nugnx.h: a small part of Nano-X's client API (nano-X.h) on the desktop's
 * SDK (nugapp.h), for porting a Nano-X program to nugdesk (the Lisa has
 * no Nano-X). nx/nano-X.h includes it: build with -I.../nugapp/nx.
 *
 * What there is: windows (each one of the app's, up to 4: the desktop
 * frames and places them), black and white, filled and framed
 * rectangles, horizontal and vertical lines, the fixed 6x13 font, bitmaps
 * (Nano-X's: rows of 16-bit words, the high bit leftmost), copies within a
 * window, the mouse's button and drags, keys, and fds to wait on. What
 * there isn't: colors (anything not white draws black), undecorated
 * windows (GrNewWindowEx gives 0, which draws nothing), cursors, focus,
 * the mouse's moves with no button held, other fonts.
 *
 * The desktop keeps no picture of these windows (NUG_REDRAWS): an exposure
 * comes as part of one is uncovered, as in Nano-X, and after a resize (an
 * UPDATE first). A window that can be resized has the program's own size
 * box (GROWINSIDE: NUG_OWN_GROW), in its content's bottom right corner.
 */
#ifndef NUGNX_H
#define NUGNX_H

typedef int GR_WINDOW_ID, GR_GC_ID, GR_FONT_ID, GR_CURSOR_ID, GR_DRAW_ID;
typedef int GR_COORD, GR_SIZE, GR_BOOL, GR_COUNT, GR_EVENT_TYPE;
typedef unsigned int GR_COLOR, GR_EVENT_MASK, GR_WM_PROPS, GR_KEY, GR_KEYMOD, GR_BUTTON;
typedef unsigned int GR_TIMEOUT;
typedef unsigned short GR_BITMAP;
typedef char GR_CHAR;

#define GR_TRUE		1
#define GR_FALSE	0
#define GR_ROOT_WINDOW_ID 1

#define MWRGB(r, g, b)	((GR_COLOR)(((b) << 16) | ((g) << 8) | (r)))
#define BLACK		MWRGB(0, 0, 0)
#define WHITE		MWRGB(255, 255, 255)
#define GRAY		MWRGB(128, 128, 128)
#define LTGRAY		MWRGB(192, 192, 192)
#define DKGRAY		MWRGB(64, 64, 64)

#define GR_MODE_COPY	0
#define GR_MODE_XOR	1
#define MWROP_COPY	0

#define GR_TFASCII	0
#define GR_TFTOP	0x0100
#define GR_TFBASELINE	0x0200
#define GR_FONT_SYSTEM_FIXED "SystemFixed"

#define GR_WM_PROPS_APPWINDOW	0x0001
#define GR_WM_PROPS_NODECORATE	0x0002
#define GR_WM_PROPS_NORESIZE	0x0004
#define GR_WM_PROPS_NOAUTOMOVE	0x0008
#define GR_WM_PROPS_SAVEUNDER	0x0010
#define GR_WM_PROPS_GROWINSIDE	0x0020

enum {
	GR_EVENT_TYPE_NONE, GR_EVENT_TYPE_TIMEOUT, GR_EVENT_TYPE_EXPOSURE,
	GR_EVENT_TYPE_BUTTON_DOWN, GR_EVENT_TYPE_BUTTON_UP,
	GR_EVENT_TYPE_MOUSE_POSITION, GR_EVENT_TYPE_KEY_DOWN,
	GR_EVENT_TYPE_UPDATE, GR_EVENT_TYPE_CLOSE_REQ, GR_EVENT_TYPE_FDINPUT,
};
#define GR_EVENTMASK(t)			(1u << (t))
#define GR_EVENT_MASK_EXPOSURE		GR_EVENTMASK(GR_EVENT_TYPE_EXPOSURE)
#define GR_EVENT_MASK_BUTTON_DOWN	GR_EVENTMASK(GR_EVENT_TYPE_BUTTON_DOWN)
#define GR_EVENT_MASK_BUTTON_UP		GR_EVENTMASK(GR_EVENT_TYPE_BUTTON_UP)
#define GR_EVENT_MASK_MOUSE_POSITION	GR_EVENTMASK(GR_EVENT_TYPE_MOUSE_POSITION)
#define GR_EVENT_MASK_KEY_DOWN		GR_EVENTMASK(GR_EVENT_TYPE_KEY_DOWN)
#define GR_EVENT_MASK_UPDATE		GR_EVENTMASK(GR_EVENT_TYPE_UPDATE)
#define GR_EVENT_MASK_UPDATE_SIZE	GR_EVENT_MASK_UPDATE
#define GR_EVENT_MASK_CLOSE_REQ		GR_EVENTMASK(GR_EVENT_TYPE_CLOSE_REQ)
#define GR_UPDATE_SIZE	1

#define GR_BUTTON_L	4
#define MWKMOD_LSHIFT	0x0001
#define MWKMOD_RSHIFT	0x0002
#define MWKMOD_SHIFT	(MWKMOD_LSHIFT | MWKMOD_RSHIFT)
#define MWKMOD_LCTRL	0x0040
#define MWKMOD_RCTRL	0x0080
#define MWKMOD_CTRL	(MWKMOD_LCTRL | MWKMOD_RCTRL)

#define MWKEY_BACKSPACE	8
#define MWKEY_TAB	9
#define MWKEY_ENTER	13
#define MWKEY_ESCAPE	27
#define MWKEY_DELETE	0xF805		/* (forward Delete, ESC [ 3 ~: not Backspace's 127) */
#define MWKEY_LEFT	0xF800
#define MWKEY_RIGHT	0xF801
#define MWKEY_UP	0xF802
#define MWKEY_DOWN	0xF803
#define MWKEY_HOME	0xF806
#define MWKEY_END	0xF807
#define MWKEY_PAGEUP	0xF808
#define MWKEY_PAGEDOWN	0xF809

typedef struct { GR_EVENT_TYPE type; GR_WINDOW_ID wid; } GR_EVENT_GENERAL;
typedef struct {
	GR_EVENT_TYPE type; GR_WINDOW_ID wid;
	GR_COORD x, y; GR_SIZE width, height;
} GR_EVENT_EXPOSURE;
typedef struct {
	GR_EVENT_TYPE type; GR_WINDOW_ID wid, subwid;
	GR_COORD rootx, rooty, x, y;
	GR_BUTTON buttons, changebuttons;
	GR_KEYMOD modifiers;
} GR_EVENT_BUTTON, GR_EVENT_MOUSE;
typedef struct {
	GR_EVENT_TYPE type; GR_WINDOW_ID wid, subwid;
	GR_COORD rootx, rooty, x, y;
	GR_BUTTON buttons;
	GR_KEYMOD modifiers;
	GR_KEY ch;
} GR_EVENT_KEYSTROKE;
typedef struct {
	GR_EVENT_TYPE type; GR_WINDOW_ID wid, subwid;
	GR_COORD x, y; GR_SIZE width, height;
	int utype;
} GR_EVENT_UPDATE;
typedef struct { GR_EVENT_TYPE type; int fd; } GR_EVENT_FDINPUT;
typedef union {
	GR_EVENT_TYPE type;
	GR_EVENT_GENERAL general;
	GR_EVENT_EXPOSURE exposure;
	GR_EVENT_BUTTON button;
	GR_EVENT_MOUSE mouse;
	GR_EVENT_KEYSTROKE keystroke;
	GR_EVENT_UPDATE update;
	GR_EVENT_FDINPUT fdinput;
} GR_EVENT;

typedef struct {
	int maxwidth, height, baseline, firstchar, lastchar, fixed;
} GR_FONT_INFO;

int GrOpen(void);
void GrClose(void);
void GrFlush(void);
GR_WINDOW_ID GrNewWindowEx(GR_WM_PROPS props, const char *title, GR_WINDOW_ID parent,
			   GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h, GR_COLOR bg);
void GrMapWindow(GR_WINDOW_ID wid);
void GrDestroyWindow(GR_WINDOW_ID wid);
void GrSelectEvents(GR_WINDOW_ID wid, GR_EVENT_MASK mask);
void GrSetWindowTitle(GR_WINDOW_ID wid, const char *title);
void GrSetFocus(GR_WINDOW_ID wid);
GR_CURSOR_ID GrNewCursor(GR_SIZE w, GR_SIZE h, GR_COORD hx, GR_COORD hy, GR_COLOR fg,
			 GR_COLOR bg, GR_BITMAP *fgbits, GR_BITMAP *bgbits);
void GrSetWindowCursor(GR_WINDOW_ID wid, GR_CURSOR_ID cid);
/* (the SDK's own: where over the window the pointer's a hand (1) or an
 * I-beam (2) -- n areas of x0 y0 x1 y1 shape) */
void nugnx_pointer_areas(GR_WINDOW_ID wid, const short *a, int n);

GR_GC_ID GrNewGC(void);
void GrSetGCForeground(GR_GC_ID gc, GR_COLOR c);
void GrSetGCBackground(GR_GC_ID gc, GR_COLOR c);
void GrSetGCUseBackground(GR_GC_ID gc, GR_BOOL on);
void GrSetGCMode(GR_GC_ID gc, int mode);
void GrSetGCFont(GR_GC_ID gc, GR_FONT_ID font);
GR_FONT_ID GrCreateFontEx(const char *name, GR_COORD h, GR_COORD w, void *props);
void GrGetFontInfo(GR_FONT_ID font, GR_FONT_INFO *fi);

void GrFillRect(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h);
void GrRect(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h);
void GrLine(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x1, GR_COORD y1, GR_COORD x2, GR_COORD y2);
void GrText(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, const void *s, int n, int flags);
void GrBitmap(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h,
	      const GR_BITMAP *bits);
void GrCopyArea(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h,
		GR_DRAW_ID src, GR_COORD sx, GR_COORD sy, int op);

void GrRegisterInput(int fd);
void GrUnregisterInput(int fd);
void GrGetNextEvent(GR_EVENT *ev);
void GrGetNextEventTimeout(GR_EVENT *ev, GR_TIMEOUT ms);
int GrQueueLength(void);

/* (the SDK's: the last press's clicks -- 2 a double click, 3 a triple) */
extern int nugnx_clicks;

/* (not Nano-X's: a part of a window drawn aside, then put there in one go
 * -- nugnx.c's, with NUGNX_OFFSCREEN; else as ever. They nest: the
 * outermost's put there) */
void nugnx_off_begin(GR_WINDOW_ID wid, int x, int y, int w, int h);
/* (a picture a byte a pixel: the color Macs' palette's -- FrogFind's FSM8) */
void nugnx_pix8(GR_WINDOW_ID wid, int x, int y, int w, int h, const unsigned char *px, int stride);
int nug_colors(void);	/* (the SDK's: 256 on a color screen, else 2) */
void nugnx_off_end(void);

extern int nugnx_direct;	/* (not Nano-X's: the next window NUG_DIRECT) */

#endif
