/*
 * Wallpaper (Settings' Wallpaper...): the desktop's pattern. A palette of
 * patterns to pick from, the chosen one in fat bits to draw in (a click
 * turns a pixel over, a drag paints), and a preview; Set Desktop puts it
 * on the desktop now, Save keeps it on a Mac disk ("NugPrefs:
 * Desktop", as Network's settings are kept): the file manager puts it back
 * whenever that disk is put in.
 *
 * The file manager does the setting (its K request): the server paints
 * the root window with the pattern (GrSetDesktopPattern) and the file
 * manager its desktop icons' backgrounds; it notes the pattern in
 * /tmp/.desktop-pattern, which this starts from.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nano-X.h"
#include "cmdkey.h"
#include "fmclient.h"

#define W	392
#define H	262
#define FX	16		/* fat bits */
#define FY	34
#define C	11		/* a fat bit, with its grid line */
#define PVX	(FX + 8 * C + 16)	/* the preview */
#define PVY	FY
#define PVW	(W - 16 - PVX)
#define PVH	(8 * C + 1)
#define SY	(FY + PVH + 14)	/* the palette's two rows */
#define SW	20		/* a swatch */
#define SG	3
#define SN	16		/* swatches a row */
#define SX	((W - SN * (SW + SG) + SG) / 2)
#define MY	(SY + 2 * (SW + SG) + 6)	/* the message */
#define BW_SAVE	96
#define BW_SET	112
#define BTN_H	20
#define BTN_Y	(H - 32)

/* the palette: 8 rows each, the top first, a 1 bit black */
static const unsigned char pats[][8] = {
	{ 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 },	/* 50% grey: the Mac's */
	{ 0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22 },	/* light grey */
	{ 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD },	/* dark grey */
	{ 0x80, 0x00, 0x08, 0x00, 0x80, 0x00, 0x08, 0x00 },	/* faint */
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },	/* white */
	{ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },	/* black */
	{ 0xFF, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00 },	/* lines across */
	{ 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88 },	/* lines down */
	{ 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 },	/* diagonal / */
	{ 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 },	/* diagonal \ */
	{ 0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0x81 },	/* wide diagonal */
	{ 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 },	/* crosshatch */
	{ 0xFF, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80 },	/* grid */
	{ 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },	/* dot grid */
	{ 0xF0, 0xF0, 0xF0, 0xF0, 0x0F, 0x0F, 0x0F, 0x0F },	/* checks */
	{ 0xCC, 0xCC, 0x33, 0x33, 0xCC, 0xCC, 0x33, 0x33 },	/* small checks */
	{ 0xFF, 0x80, 0x80, 0x80, 0xFF, 0x08, 0x08, 0x08 },	/* bricks */
	{ 0x10, 0x28, 0x44, 0x82, 0x44, 0x28, 0x10, 0x00 },	/* diamonds */
	{ 0x3C, 0x42, 0x81, 0x81, 0x81, 0x81, 0x42, 0x3C },	/* rings */
	{ 0x00, 0x00, 0x18, 0x3C, 0x3C, 0x18, 0x00, 0x00 },	/* polka dots */
	{ 0x00, 0x81, 0x42, 0x24, 0x18, 0x00, 0x00, 0x00 },	/* chevrons */
	{ 0x00, 0x30, 0x48, 0x84, 0x03, 0x00, 0x00, 0x00 },	/* waves */
	{ 0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00 },	/* stripes across */
	{ 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC },	/* stripes down */
	{ 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0x00 },	/* tiles */
	{ 0x22, 0x00, 0x88, 0x00, 0x22, 0x00, 0x88, 0x00 },	/* sparse */
	{ 0x66, 0xFF, 0xFF, 0x7E, 0x3C, 0x18, 0x00, 0x00 },	/* hearts */
	{ 0x10, 0x10, 0xFE, 0x38, 0x6C, 0x00, 0x00, 0x00 },	/* stars */
	{ 0x00, 0x1C, 0x3E, 0x7F, 0x3E, 0x1C, 0x00, 0x00 },	/* nuggets */
	{ 0x18, 0x18, 0xFF, 0x18, 0x18, 0x18, 0x00, 0x00 },	/* crosses */
	{ 0xF0, 0x88, 0x88, 0xF0, 0x0F, 0x11, 0x11, 0x0F },	/* boxes */
	{ 0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00 },	/* fine dots */
};
#define NPAT	(int)(sizeof(pats) / sizeof(pats[0]))

static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int fh = 13, held = -1, sel = 0, paint = -1;
static unsigned char pat[8], cur[8];	/* the one shown; the desktop's */
static char msg[96];
static GR_BITMAP *pvbuf;	/* the preview's rows (heap: nxapps' data is tight) */

enum { B_SAVE, B_SET, NB };

static int bx(int i)
{
	return i == B_SET ? W - 16 - BW_SET : 16;
}

static int bw(int i)
{
	return i == B_SET ? BW_SET : BW_SAVE;
}

static void fill(int x, int y, int w, int h, GR_COLOR c)
{
	GrSetGCForeground(gc, c);
	GrFillRect(win, gc, x, y, w, h);
	GrSetGCForeground(gc, BLACK);
}

static int tw(const char *s)
{
	GR_SIZE w, h, b;

	GrGetGCTextSize(gc, (char *)s, -1, GR_TFASCII, &w, &h, &b);
	return w;
}

static void text(int x, int y, const char *s)
{
	GrText(win, gc, x, y, (char *)s, -1, GR_TFASCII | GR_TFTOP);
}

/* the pattern p over x, y, w, h (w at most 256; rows through pvbuf) */
static void tile(const unsigned char *p, int x, int y, int w, int h)
{
	int words = (w + 15) / 16, r, j, done = 0;

	GrSetGCUseBackground(gc, GR_TRUE);
	GrSetGCBackground(gc, WHITE);
	while (done < h) {
		int n = h - done > 40 ? 40 : h - done;

		for (r = 0; r < n; r++)
			for (j = 0; j < words; j++)
				pvbuf[r * words + j] = p[(done + r) & 7] << 8 | p[(done + r) & 7];
		GrBitmap(win, gc, x, y + done, w, n, pvbuf);
		done += n;
	}
	GrSetGCUseBackground(gc, GR_FALSE);
}

static void draw_cell(int r, int c)
{
	int on = pat[r] >> (7 - c) & 1;

	fill(FX + 1 + c * C, FY + 1 + r * C, C - 1, C - 1, on ? BLACK : WHITE);
}

static void draw_fat(void)
{
	int r, c;

	GrRect(win, gc, FX, FY, 8 * C + 1, 8 * C + 1);
	for (r = 1; r < 8; r++) {
		GrLine(win, gc, FX, FY + r * C, FX + 8 * C, FY + r * C);
		GrLine(win, gc, FX + r * C, FY, FX + r * C, FY + 8 * C);
	}
	for (r = 0; r < 8; r++)
		for (c = 0; c < 8; c++)
			draw_cell(r, c);
}

static void draw_preview(void)
{
	GrRect(win, gc, PVX, PVY, PVW, PVH);
	tile(pat, PVX + 1, PVY + 1, PVW - 2, PVH - 2);
}

static void draw_swatch(int i)
{
	int x = SX + i % SN * (SW + SG), y = SY + i / SN * (SW + SG);

	/* the chosen one: a heavier frame round it */
	fill(x - 2, y - 2, SW + 4, SW + 4, WHITE);
	tile(pats[i], x + 1, y + 1, SW - 2, SW - 2);
	GrRect(win, gc, x, y, SW, SW);
	if (i == sel) {
		GrRect(win, gc, x - 1, y - 1, SW + 2, SW + 2);
		GrRect(win, gc, x - 2, y - 2, SW + 4, SW + 4);
	}
}

static void draw_msg(void)
{
	fill(16, MY, W - 32, fh + 2, WHITE);
	text(16, MY, msg);
}

static void draw_button(int i)
{
	static const char *const lab[NB] = { "Save", "Set Desktop" };
	int x = bx(i), w = bw(i);

	fill(x - 3, BTN_Y - 3, w + 6, BTN_H + 6, WHITE);
	fill(x, BTN_Y, w, BTN_H, i == held ? BLACK : WHITE);
	GrRect(win, gc, x, BTN_Y, w, BTN_H);
	if (i == B_SET) {	/* the default */
		GrRect(win, gc, x - 2, BTN_Y - 2, w + 4, BTN_H + 4);
		GrRect(win, gc, x - 3, BTN_Y - 3, w + 6, BTN_H + 6);
	}
	if (i == held)
		GrSetGCForeground(gc, WHITE);
	text(x + (w - tw(lab[i])) / 2, BTN_Y + (BTN_H - fh) / 2, lab[i]);
	GrSetGCForeground(gc, BLACK);
}

static void draw_all(void)
{
	int i;

	fill(0, 0, W, H, WHITE);
	text(16, 10, "Pick a pattern, or click in the big one to draw.");
	draw_fat();
	draw_preview();
	for (i = 0; i < NPAT; i++)
		draw_swatch(i);
	draw_msg();
	for (i = 0; i < NB; i++)
		draw_button(i);
}

static void hex(char *h)
{
	int i;

	for (i = 0; i < 8; i++)
		sprintf(h + 2 * i, "%02X", pat[i]);
}

/* on the desktop now: the file manager does it */
static int set_desktop(void)
{
	char h[17];

	hex(h);
	if (fmc_ask('K', 0, h)) {
		snprintf(msg, sizeof(msg), "%s", fmc_why);
		return 1;
	}
	memcpy(cur, pat, 8);
	snprintf(msg, sizeof(msg), "Desktop pattern applied.");
	return 0;
}

/* the pattern changed (picked or drawn): say whether it's the desktop's */
static void pat_msg(void)
{
	const char *m = memcmp(pat, cur, 8) ? "Apply new desktop pattern." :
		"This is the current desktop pattern.";

	if (strcmp(msg, m)) {
		snprintf(msg, sizeof(msg), "%s", m);
		draw_msg();
	}
}

/* on a Mac disk, as NugPrefs:Desktop (and on the desktop) */
static void save(void)
{
	char h[17];
	FILE *f;
	int i;

	if (set_desktop()) {
		draw_msg();
		return;
	}
	snprintf(msg, sizeof(msg), "Saving...");
	draw_msg();
	GrFlush();
	if (fmc_vols()) {
		snprintf(msg, sizeof(msg), "To save it, insert a Mac disk.");
		return;
	}
	i = fmc_get("NugPrefs", "Desktop");	/* (where it is already) */
	unlink(fmc_data);
	if (!(f = fopen(fmc_data, "w"))) {
		snprintf(msg, sizeof(msg), "The RAM disk is full.");
		return;
	}
	hex(h);
	fprintf(f, "pattern=%s\n", h);
	fclose(f);
	if (fmc_put(i, "NugPrefs", "Desktop"))
		snprintf(msg, sizeof(msg), "Not saved: %s", fmc_why);
	else
		snprintf(msg, sizeof(msg), "Saved on the disk \"%s\": it comes back with it.",
			 fmc_why);
}

static void choose(int i)
{
	int old = sel;

	sel = i;
	memcpy(pat, pats[i], 8);
	if (old >= 0)
		draw_swatch(old);
	draw_swatch(i);
	draw_fat();
	draw_preview();
	pat_msg();
}

/* a fat bit painted (v 0 or 1): no palette pattern now */
static void set_bit(int r, int c, int v)
{
	unsigned char m = 0x80 >> c;

	if (((pat[r] & m) != 0) == v)
		return;
	pat[r] ^= m;
	draw_cell(r, c);
	draw_preview();
	if (sel >= 0) {
		int old = sel;

		sel = -1;
		draw_swatch(old);
	}
	pat_msg();
}

static int fat_at(int x, int y, int *r, int *c)
{
	if (x < FX + 1 || y < FY + 1 || x >= FX + 8 * C || y >= FY + 8 * C)
		return 0;
	*c = (x - FX - 1) / C;
	*r = (y - FY - 1) / C;
	return 1;
}

static int swatch_at(int x, int y)
{
	int i;

	for (i = 0; i < NPAT; i++) {
		int sx = SX + i % SN * (SW + SG), sy = SY + i / SN * (SW + SG);

		if (x >= sx && x < sx + SW && y >= sy && y < sy + SW)
			return i;
	}
	return -1;
}

static int btn_at(int x, int y)
{
	int i;

	for (i = 0; i < NB; i++)
		if (x >= bx(i) && x < bx(i) + bw(i) && y >= BTN_Y && y < BTN_Y + BTN_H)
			return i;
	return -1;
}

static void quit(void)
{
	fmc_cleanup();
	GrClose();
	exit(0);
}

/* the pattern on the desktop now (the file manager notes it), or the grey */
static void start_pattern(void)
{
	FILE *f = fopen("/tmp/.desktop-pattern", "r");
	char h[20];
	int i;

	memcpy(pat, pats[0], 8);
	if (f) {
		if (fgets(h, sizeof(h), f) && strlen(h) >= 16)
			for (i = 0; i < 8; i++) {
				char t[3] = { h[2 * i], h[2 * i + 1], 0 };

				pat[i] = strtoul(t, NULL, 16);
			}
		fclose(f);
	}
	memcpy(cur, pat, 8);
	sel = -1;
	for (i = 0; i < NPAT; i++)
		if (!memcmp(pat, pats[i], 8))
			sel = i;
}

int main(void)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID font;
	int r, c, i;

	pvbuf = malloc(16 * 40 * sizeof(*pvbuf));
	if (!pvbuf || GrOpen() < 0)
		return 1;
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrGetFontInfo(font, &fi);
	fh = fi.height;
	gc = GrNewGC();
	GrSetGCFont(gc, font);
	GrSetGCUseBackground(gc, GR_FALSE);
	start_pattern();
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE, "Wallpaper",
			    GR_ROOT_WINDOW_ID, -1, -1, W, H, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_MOUSE_POSITION |
		       GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(win);
	GrSetFocus(win);
	for (;;) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			draw_all();
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (fat_at(ev.button.x, ev.button.y, &r, &c)) {
				paint = !(pat[r] >> (7 - c) & 1);	/* (the drag paints so) */
				set_bit(r, c, paint);
			} else if ((i = swatch_at(ev.button.x, ev.button.y)) >= 0)
				choose(i);
			else if ((held = btn_at(ev.button.x, ev.button.y)) >= 0)
				draw_button(held);
			break;
		case GR_EVENT_TYPE_MOUSE_POSITION:
			if (paint >= 0 && fat_at(ev.mouse.x, ev.mouse.y, &r, &c))
				set_bit(r, c, paint);
			break;
		case GR_EVENT_TYPE_BUTTON_UP:
			paint = -1;
			if (held >= 0) {
				int b = held;

				held = -1;
				draw_button(b);
				if (btn_at(ev.button.x, ev.button.y) == b) {
					if (b == B_SET)
						set_desktop();
					else
						save();
					draw_msg();
				}
			}
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			c = ev.keystroke.ch;
			if (c == '\r' || c == '\n') {
				set_desktop();
				draw_msg();
			} else if (c == 27 || ((ev.keystroke.modifiers & MWKMOD_CTRL) &&
				   (cmd_letter(c) == 'w' || cmd_letter(c) == 'q')))
				quit();
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			quit();
		}
	}
}
