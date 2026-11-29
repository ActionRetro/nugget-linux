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
 * move of it (a move reports only where it is in its frame).
 */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nano-X.h"

#define EW	30		/* an eye's size */
#define EH	40
#define GAP	4		/* around and between them */
#define RING	2		/* the eye's outline */
#define PR	5		/* the pupil's radius */
#define W	(2 * EW + 3 * GAP)
#define H	(EH + 2 * GAP)
#define WORDS	((EW + 15) / 16)
#define REST_MS	150

static GR_WINDOW_ID win;
static GR_GC_ID gc;
static GR_BITMAP white[EH * WORDS];	/* the eye without its pupil */
static GR_BITMAP bits[EH * WORDS];
static int wx, wy;			/* the window on the screen */
static int px[2] = { 99, 99 }, py[2];	/* the pupils, from the eyes' centres */
static int mx = 256, my = 171;		/* the pointer */

static void dot(GR_BITMAP *b, int x, int y)
{
	b[y * WORDS + (x >> 4)] |= 0x8000 >> (x & 15);
}

/* inside the ellipse with these radii (doubled: centred between pixels) */
static int inside(int x2, int y2, int a2, int b2)
{
	return (long)x2 * x2 * b2 * b2 + (long)y2 * y2 * a2 * a2 <= (long)a2 * a2 * b2 * b2;
}

/* the outline: inside the eye, not inside its white */
static void make_eye(void)
{
	int x, y;

	for (y = 0; y < EH; y++)
		for (x = 0; x < EW; x++) {
			int x2 = 2 * x + 1 - EW, y2 = 2 * y + 1 - EH;

			if (inside(x2, y2, EW, EH) &&
			    !inside(x2, y2, EW - 2 * RING, EH - 2 * RING))
				dot(white, x, y);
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
static void aim(int i, int *ox, int *oy)
{
	int cx = wx + GAP + i * (EW + GAP) + EW / 2, cy = wy + GAP + EH / 2;
	long dx = mx - cx, dy = my - cy;
	long ra = EW / 2 - RING - PR - 1, rb = EH / 2 - RING - PR - 1;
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

static void draw_eye(int i)
{
	int x, y, cx = EW / 2 + px[i], cy = EH / 2 + py[i];

	memcpy(bits, white, sizeof(bits));
	for (y = -PR; y <= PR; y++)
		for (x = -PR; x <= PR; x++)
			if (x * x + y * y <= PR * PR + 1)
				dot(bits, cx + x, cy + y);
	GrBitmap(win, gc, GAP + i * (EW + GAP), GAP, EW, EH, bits);
}

/* the pupils moved (or force): draw the eyes that changed */
static int update(int force)
{
	int i, nx, ny, drawn = 0;

	for (i = 0; i < 2; i++) {
		aim(i, &nx, &ny);
		if (force || nx != px[i] || ny != py[i]) {
			px[i] = nx;
			py[i] = ny;
			draw_eye(i);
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
	wx = info.x;
	wy = info.y;
	if (info.parent && info.parent != GR_ROOT_WINDOW_ID) {
		GrGetWindowInfo(info.parent, &pinfo);
		wx += pinfo.x;
		wy += pinfo.y;
	}
}

int main(void)
{
	GR_EVENT ev;

	if (GrOpen() < 0)
		return 1;
	make_eye();
	gc = GrNewGC();
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_TRUE);
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE, "Eyes",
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
			if (update(0)) {
				GrFlush();
				usleep(REST_MS * 1000);
			}
			break;
		case GR_EVENT_TYPE_UPDATE:
			if (ev.update.utype == GR_UPDATE_MOVE ||
			    ev.update.utype == GR_UPDATE_MAP)
				locate();
			break;
		case GR_EVENT_TYPE_EXPOSURE:	/* (rare: where it is, again) */
			locate();
			update(1);
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
