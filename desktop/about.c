/*
 * About Nugget Linux (the triangle menu's About...): a program of its own,
 * as any other: the desktop and its menu bar go on while it's open, and it
 * can be moved and minimized. The Action Retro logo at its left (64x64,
 * aboutlogo.h: mkwmicons.py makes it from icons/actionretro-logo.png), what
 * this Mac is and has beside it, OK under them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include "nano-X.h"
#include "cmdkey.h"
#include "aboutlogo.h"
#include "nugget_rom.h"

#define TX	(16 + 64 + 18)		/* the text's left */
#define BW	76
#define BH	20

static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int fh = 13, W, H, held;
/* (allocated at the start: nxapps's programs share one static data
 * block, so what's here all of them would pay for) */
static struct ab_vars {
	char lines[9][64];
} *V;
#define lines	(V->lines)
static int nlines;

static void info(void)
{
	char line[96], rel[32] = "?", mem[24] = "", up[48];
	enum nugget_rom_model rom = nugget_rom_model(NUGGET_ROM_BASE);
	const char *model = rom == NUGGET_ROM_CLASSIC ? " Classic" :
			    rom == NUGGET_ROM_PLUS ? " Plus" : "";
	long total = 0, avail = 0, secs = 0, ram = 0;
	struct utsname u;
	FILE *f;

	if (!uname(&u)) {		/* "7.3.5-g4fa7985a3433": 7.3.5 */
		snprintf(rel, sizeof(rel), "%s", u.release);
		rel[strcspn(rel, "-")] = 0;
	}
	if ((f = fopen("/proc/meminfo", "r"))) {
		while (fgets(line, sizeof(line), f))
			if (!strncmp(line, "MemTotal:", 9))
				total = atol(line + 9);
			else if (!strncmp(line, "MemAvailable:", 13))
				avail = atol(line + 13);
		fclose(f);
	}
	/* the RAM fitted: the main screen is 0x5900 below its top */
	if ((f = fopen("/proc/iomem", "r"))) {
		while (fgets(line, sizeof(line), f))
			if (strstr(line, "macplusfb"))
				ram = (strtoul(line, NULL, 16) + 0x5900) / 1024;
		fclose(f);
	}
	if ((f = fopen("/proc/uptime", "r"))) {
		if (fgets(line, sizeof(line), f))
			secs = atol(line);
		fclose(f);
	}
	if (ram >= 1024)
		snprintf(mem, sizeof(mem), "%ld%s MB, ", ram / 1024, ram % 1024 >= 512 ? ".5" : "");
	if (secs < 60)
		snprintf(up, sizeof(up), "%ld seconds", secs);
	else if (secs < 3600)
		snprintf(up, sizeof(up), "%ld minute%s", secs / 60, secs < 120 ? "" : "s");
	else
		snprintf(up, sizeof(up), "%ld hour%s, %ld minute%s", secs / 3600,
			 secs < 7200 ? "" : "s", secs / 60 % 60, secs / 60 % 60 == 1 ? "" : "s");
	snprintf(lines[0], 64, "Nugget Linux on the Macintosh%s", model);
	snprintf(lines[1], 64, "Developed by Sean Malseed (Action Retro)");
	lines[2][0] = 0;
	snprintf(lines[3], 64, "Computer: Macintosh%s, Motorola 68000 at 7.83 MHz", model);
	snprintf(lines[4], 64, "Screen: 512 x 342, black and white");
	snprintf(lines[5], 64, "Memory: %s%ld KB for programs, %ld KB free", mem, total, avail);
	snprintf(lines[6], 64, "System: Linux %s without an MMU, Nano-X, BusyBox", rel);
	snprintf(lines[7], 64, "Desktop: Nugget Advanced Desktop System (NADS)");
	snprintf(lines[8], 64, "Running for %s", up);
	nlines = 9;
}

static void draw(void)
{
	int i, bx = W - 16 - BW, by = H - 30;

	GrSetGCForeground(gc, WHITE);
	GrFillRect(win, gc, 0, 0, W, H);
	GrSetGCForeground(gc, BLACK);
	GrBitmap(win, gc, 16, 14, 64, 64, (GR_BITMAP *)about_logo);
	for (i = 0; i < nlines; i++)
		GrText(win, gc, TX, 14 + i * (fh + 2), lines[i], -1, GR_TFASCII | GR_TFTOP);
	/* OK: the default (a heavier box), inverted while held */
	if (held)
		GrFillRect(win, gc, bx, by, BW, BH);
	else
		GrRect(win, gc, bx, by, BW, BH);
	GrRect(win, gc, bx - 2, by - 2, BW + 4, BH + 4);
	GrSetGCForeground(gc, held ? WHITE : BLACK);
	{
		GR_SIZE tw, th, tb;

		GrGetGCTextSize(gc, "OK", 2, GR_TFASCII, &tw, &th, &tb);
		GrText(win, gc, bx + (BW - tw) / 2, by + (BH - fh) / 2, "OK", 2, GR_TFASCII | GR_TFTOP);
	}
	GrSetGCForeground(gc, BLACK);
}

static int on_ok(int x, int y)
{
	return x >= W - 16 - BW && x < W - 16 && y >= H - 30 && y < H - 30 + BH;
}

int main(void)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID font;
	GR_SIZE tw, th, tb;
	int i;

	if (!(V = calloc(1, sizeof(*V))))
		return 1;
	if (GrOpen() < 0)
		return 1;
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrGetFontInfo(font, &fi);
	fh = fi.height;
	gc = GrNewGC();
	GrSetGCFont(gc, font);
	GrSetGCUseBackground(gc, GR_FALSE);
	info();
	W = 360;
	for (i = 0; i < nlines; i++) {
		GrGetGCTextSize(gc, lines[i], -1, GR_TFASCII, &tw, &th, &tb);
		if (TX + tw + 16 > W)
			W = TX + tw + 16;
	}
	if (W > 500)
		W = 500;
	H = 14 + nlines * (fh + 2) + 46;
	/* centred, as it was (the frame there: a border round it, the caption) */
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE | GR_WM_PROPS_NOAUTOMOVE,
			    "About", GR_ROOT_WINDOW_ID, (512 - W - 2) / 2, (342 - H - 22) / 2,
			    W, H, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(win);
	GrSetFocus(win);
	for (;;) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			draw();
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (on_ok(ev.button.x, ev.button.y)) {
				held = 1;
				draw();
			}
			break;
		case GR_EVENT_TYPE_BUTTON_UP:
			if (held) {
				held = 0;
				if (on_ok(ev.button.x, ev.button.y)) {
					GrClose();
					return 0;
				}
				draw();
			}
			break;
		case GR_EVENT_TYPE_KEY_DOWN:	/* Return, Esc, Command-W, -Q */
			if (ev.keystroke.ch == '\r' || ev.keystroke.ch == '\n' ||
			    ev.keystroke.ch == 27 || ((ev.keystroke.modifiers & MWKMOD_CTRL) &&
			    (cmd_letter(ev.keystroke.ch) == 'w' || cmd_letter(ev.keystroke.ch) == 'q'))) {
				GrClose();
				return 0;
			}
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
