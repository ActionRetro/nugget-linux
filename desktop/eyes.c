/*
 * Eyes: two eyes that follow the pointer, for the Nugget Linux desktop
 * (after X's xeyes; our own, small).
 *
 * The pointer's moves come from the root window (GR_EVENT_MASK_MOUSE_POSITION
 * there: every move, wherever the pointer is; the server keeps only the
 * latest one queued). Nothing happens while the mouse is still. When it
 * moves, an eye is drawn again only if its pupil moved, as one bitmap, and
 * then Eyes rests a moment (REST_MS), so a fast mouse costs at most a few
 * redraws a second on the Plus.
 *
 * Its window's place on the screen: asked for at the start and after each
 * move of it (a move reports only where it is in its frame). Minimized, its
 * tile is live (GR_WM_PROPS_LIVETILE): two small eyes in it, still looking.
 */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nano-X.h"

#define GAP	4		/* around and between the window's eyes */
#define W	(2 * 30 + 3 * GAP)
#define H	(40 + 2 * GAP)
#define MAXH	40
#define REST_MS	150

/* a pair of eyes: their size, outline, pupil, and where they are */
struct eyes {
	int ew, eh, ring, pr;		/* an eye's size, its outline, the pupil's radius */
	int x0, y0, gap;		/* the first eye in its window, the gap */
	GR_WINDOW_ID wid;
	int sx, sy;			/* the window on the screen */
	int px[2], py[2];		/* the pupils, from the eyes' centers */
	GR_BITMAP white[MAXH * 2];	/* an eye without its pupil */
};

static struct eyes big = { 30, 40, 2, 5, GAP, GAP, GAP, 0, 0, 0, { 99, 99 } };
static struct eyes small = { 15, 22, 1, 2, 10, 5, 2, 0, 0, 0, { 99, 99 } };
static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int mx = 256, my = 171;		/* the pointer */

static int words(const struct eyes *e)
{
	return (e->ew + 15) / 16;
}

static void dot(GR_BITMAP *b, int w, int x, int y)
{
	b[y * w + (x >> 4)] |= 0x8000 >> (x & 15);
}

/* inside the ellipse with these radii (doubled: centered between pixels) */
static int inside(int x2, int y2, int a2, int b2)
{
	return (long)x2 * x2 * b2 * b2 + (long)y2 * y2 * a2 * a2 <= (long)a2 * a2 * b2 * b2;
}

/* the outline: inside the eye, not inside its white */
static void make_eye(struct eyes *e)
{
	int x, y;

	for (y = 0; y < e->eh; y++)
		for (x = 0; x < e->ew; x++) {
			int x2 = 2 * x + 1 - e->ew, y2 = 2 * y + 1 - e->eh;

			if (inside(x2, y2, e->ew, e->eh) &&
			    !inside(x2, y2, e->ew - 2 * e->ring, e->eh - 2 * e->ring))
				dot(e->white, words(e), x, y);
		}
}

static long isqrt(long n)
{
	long r = 0, b = 1L << 30;

	while (b > n)
		b >>= 2;
	while (b) {
		if (n >= r + b) {
			n -= r + b;
			r = (r >> 1) + b;
		} else
			r >>= 1;
		b >>= 2;
	}
	return r;
}

/* where eye i's pupil goes: toward the pointer, kept inside its white */
static void aim(const struct eyes *e, int i, int *ox, int *oy)
{
	int cx = e->sx + e->x0 + i * (e->ew + e->gap) + e->ew / 2, cy = e->sy + e->y0 + e->eh / 2;
	long dx = mx - cx, dy = my - cy;
	long ra = e->ew / 2 - e->ring - e->pr - 1, rb = e->eh / 2 - e->ring - e->pr - 1;
	long k = dx * dx * rb * rb + dy * dy * ra * ra;

	if (k <= ra * ra * rb * rb) {		/* the pointer's in the eye */
		*ox = dx;
		*oy = dy;
	} else {
		k = isqrt(k);
		*ox = dx * ra * rb / k;
		*oy = dy * ra * rb / k;
	}
}

static void draw_eye(const struct eyes *e, int i)
{
	GR_BITMAP bits[MAXH * 2];
	int x, y, w = words(e), cx = e->ew / 2 + e->px[i], cy = e->eh / 2 + e->py[i];

	memcpy(bits, e->white, sizeof(bits));
	for (y = -e->pr; y <= e->pr; y++)
		for (x = -e->pr; x <= e->pr; x++)
			if (x * x + y * y <= e->pr * e->pr + 1)
				dot(bits, w, cx + x, cy + y);
	GrBitmap(e->wid, gc, e->x0 + i * (e->ew + e->gap), e->y0, e->ew, e->eh, bits);
}

/* the pupils moved (or force): draw the eyes that changed */
static int update(struct eyes *e, int force)
{
	int i, nx, ny, drawn = 0;

	for (i = 0; i < 2; i++) {
		aim(e, i, &nx, &ny);
		if (force || nx != e->px[i] || ny != e->py[i]) {
			e->px[i] = nx;
			e->py[i] = ny;
			draw_eye(e, i);
			drawn = 1;
		}
	}
	return drawn;
}

/* the window's place on the screen (its frame's, plus its in the frame) */
static void locate(void)
{
	GR_WINDOW_INFO info, pinfo;

	GrGetWindowInfo(win, &info);
	big.sx = info.x;
	big.sy = info.y;
	if (info.parent && info.parent != GR_ROOT_WINDOW_ID) {
		GrGetWindowInfo(info.parent, &pinfo);
		big.sx += pinfo.x;
		big.sy += pinfo.y;
	}
}

/* the tile's inside (its frame and label the window manager's) */
static void draw_tile(void)
{
	GrSetGCForeground(gc, WHITE);
	GrFillRect(small.wid, gc, 1, 1, 49, 33);
	GrSetGCForeground(gc, BLACK);
	update(&small, 1);
}

int main(void)
{
	GR_EVENT ev;

	if (GrOpen() < 0)
		return 1;
	make_eye(&big);
	make_eye(&small);
	gc = GrNewGC();
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_TRUE);
	win = big.wid = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE |
				      GR_WM_PROPS_LIVETILE, "Eyes",
				      GR_ROOT_WINDOW_ID, -1, -1, W, H, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_CLOSE_REQ |
		       GR_EVENT_MASK_UPDATE);
	GrSelectEvents(GR_ROOT_WINDOW_ID, GR_EVENT_MASK_MOUSE_POSITION);
	GrMapWindow(win);
	for (;;) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_MOUSE_POSITION:
			mx = ev.mouse.rootx;
			my = ev.mouse.rooty;
			if (update(small.wid ? &small : &big, 0)) {
				GrFlush();
				usleep(REST_MS * 1000);
			}
			break;
		case GR_EVENT_TYPE_UPDATE:
			if (ev.update.utype == GR_UPDATE_TILE) {	/* minimized */
				small.wid = ev.update.subwid;
				small.sx = ev.update.x;
				small.sy = ev.update.y;
				draw_tile();
			} else if (ev.update.utype == GR_UPDATE_UNTILE)
				small.wid = 0;
			else if (ev.update.utype == GR_UPDATE_MOVE ||
				 ev.update.utype == GR_UPDATE_MAP)
				locate();
			break;
		case GR_EVENT_TYPE_EXPOSURE:	/* (rare: where it is, again) */
			if (small.wid && ev.exposure.wid == small.wid)
				draw_tile();
			else if (ev.exposure.wid == win) {
				locate();
				update(&big, 1);
			}
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
