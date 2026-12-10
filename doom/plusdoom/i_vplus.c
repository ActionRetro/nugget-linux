/*-----------------------------------------------------------------------------
 *
 *  Copyright (C) 2023-2026 Frenkel Smeijers (i_neogev.c, which this follows)
 *  Copyright (C) 2026 the Nugget Linux port
 *
 *  This program is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License
 *  as published by the Free Software Foundation; either version 2
 *  of the License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 * DESCRIPTION:
 *      Video for the Mac Plus (Nugget Linux), after the Neo Geo's
 *      (i_neogev.c): the view drawn in palette indexes (low detail, 60 x 80,
 *      by default: build.sh's VWIDTH), each pixel a 4 x 4 dither of its
 *      brightness, doubled across in low detail; the text (the menus, the
 *      status bar) a grid of its own over it, 60 x 40, in the PC's 8 x 8
 *      font; and the full-screen pictures from SCREENS.BIN (mkscreens.py,
 *      from the player's WAD). 480 x 320 in the middle of the screen, only
 *      what changed drawn again, the inner loops by hand (plusasm.S).
 *
 *-----------------------------------------------------------------------------*/

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>

#include "compiler.h"

#include "i_system.h"
#include "i_video.h"
#include "i_vtext.h"
#include "m_random.h"
#include "r_defs.h"
#include "v_video.h"
#include "w_wad.h"

#include "globdata.h"
#include "font8x8.h"

#define DITHER_CHARACTER 0x00

extern const int16_t CENTERY;

/*
 * Three layers, put together as they're shown:
 *   the view: VIEWWINDOWWIDTH x VIEWWINDOWHEIGHT palette indexes, each a
 *     4 x 4 dither of its brightness on the screen;
 *   the text: TEXTWIDTH x TEXTHEIGHT cells, each 0 (none: the view shows)
 *     or a character (its color in the high byte), 8 x 8 over the view;
 *   a picture (the title, the help, the intermission's map): 480 x 320,
 *     1 bit, from SCREENS.BIN (mkscreens.py), shown whole while it's up.
 * Each 8 x 8 block of the screen (2 x 2 of the view's, one text cell)
 * drawn again only when what's in it changed.
 */
#define VW	VIEWWINDOWWIDTH
#define VH	VIEWWINDOWHEIGHT
static uint8_t _s_view[VW * VH] __attribute__((aligned(4)));	/* (read a word at a time: plusasm.S) */
static uint16_t _s_text[TEXTWIDTH * TEXTHEIGHT];
#if VW == TEXTWIDTH		/* (low detail: a view pixel a block across) */
#define LODETAIL 1
static uint16_t _s_shown[TEXTWIDTH * TEXTHEIGHT];	/* (each block as drawn: its two pixels, or text) */
/* (a row with no text: two blocks at a time -- each pair as drawn, and
 * which way each row was last drawn) */
static uint32_t _s_shown2[TEXTWIDTH * TEXTHEIGHT / 2];
static uint8_t row_paired[TEXTHEIGHT];
#else
static uint32_t _s_shown[TEXTWIDTH * TEXTHEIGHT];	/* (each block as drawn: its four pixels, or text) */
#endif
static uint16_t _s_shown_text[TEXTWIDTH * TEXTHEIGHT];
/* (each text row: changed since it was shown; and has any text in it) */
static uint8_t text_changed[TEXTHEIGHT], text_any[TEXTHEIGHT];
static int8_t raw_up = -1, raw_shown = -1;		/* (the picture up, and the one on the screen) */
static const uint8_t *screens;				/* (SCREENS.BIN, mapped) */

/* the Plus's screen: 512 x 342, 64 bytes a row, 1 black; the blocks in its middle */
#define FB_STRIDE	64
#define FB_X0		((512 - TEXTWIDTH * 8) / 16)		/* (bytes) */
#define FB_Y0		((342 - TEXTHEIGHT * 8) / 2)
static uint8_t *fb;

/* 17 levels of a 4 x 4 Bayer matrix: each pair of levels' bytes, for a
 * block's 4 rows (the left pixel the high 4 bits); 1 black */
static uint8_t pair[17 * 17][4];
/* (and low detail's: each level's 4 rows, a byte across -- the 4 x 4 twice) */
static uint8_t pats[17][4];
static uint16_t pairw[17 * 17][4];	/* (and two of them side by side, a word) */
/* each palette index's level, in the palette now; and as plusasm.S's
 * offsets into pair, side by side: a left pixel's (level * 17 * 4), a
 * right's (level * 4) */
static uint8_t level[256];
/* (each color, a little darker: one 4 levels down -- the edges of walls and
 * things (R_DrawColumnEdged): where a wall meets the floor or the ceiling,
 * and the top and foot of a thing, so they stand out from what's behind) */
#define EDGE_DARKER 4
static uint8_t darker[256];
static uint16_t lev[512];
static uint16_t levw[512];	/* (low detail's offsets into pairw, side by side) */

void plus_col(uint8_t *dest, const uint8_t *source, const uint8_t *colormap,
	      uint32_t frac, uint32_t step, int count);
void plus_blocks(uint8_t *fb, const uint8_t *view, const uint16_t *text,
		 uint32_t *was, int n, const uint16_t *lev, const uint8_t *pairs);
void plus_blocks_lo(uint8_t *fb, const uint8_t *view, const uint16_t *text,
		    uint16_t *was, int n, const uint16_t *lev, const uint8_t *pats);
void plus_flat(uint8_t *dest, int color, int count);
void plus_blocks_lo2(uint8_t *fb, const uint8_t *view, uint32_t *was,
		     int n, const uint16_t *lev, const uint16_t *pairs);


static int16_t palettelumpnum;
static int16_t levels_lump = -1;	/* (the lump levels[] are of) */


void I_ReloadPalette(void)
{
	char lumpName[8] = "PLAYPAL";
	if (_g_gamma != 0)
	{
		lumpName[7] = '0' + _g_gamma;
	}

	palettelumpnum = W_GetNumForName(lumpName);
	levels_lump = -1;			/* (its levels: worked out again) */
}


/* a palette (the Neo Geo's colors: 16 bits, RGB 5 bits each, their low bits
 * in 14..12) into levels: brightness, stretched (the darkest fifth black,
 * the brightest third white) */
/* every palette's levels, worked out once (the damage and pickup flashes
 * change the palette often: dividing for each of 256 colors each time
 * cost ~2% of the game) */
#define MAXPALS 16
static uint8_t levels[MAXPALS][256];

static void I_UploadNewPalette(int8_t pal)
{
	int i;

	if (levels_lump != palettelumpnum) {
		const uint16_t *palette_lump = W_GetLumpByNum(palettelumpnum);
		int n = W_LumpLength(palettelumpnum) / 512, p;

		for (p = 0; p < n && p < MAXPALS; p++)
			for (i = 0; i < 256; i++) {
				uint16_t c = palette_lump[256 * p + i];
				int r = ((c >> 7) & 0x1e) | ((c >> 14) & 1);
				int g = ((c >> 3) & 0x1e) | ((c >> 13) & 1);
				int b = ((c << 1) & 0x1e) | ((c >> 12) & 1);
				int l = (r * 30 + g * 59 + b * 11) / 31;	/* (0..100) */

				l = (l - 20) * 16 / 50;	/* (20..70 across the 17: Doom's mostly middling) */
				levels[p][i] = l < 0 ? 0 : l > 16 ? 16 : l;
			}
		levels_lump = palettelumpnum;
		{		/* (the darker ones, from the palette as it mostly is) */
			int16_t of[17];
			int l, j;

			for (l = 0; l <= 16; l++)
				of[l] = -1;
			for (i = 0; i < 256; i++)
				if (of[levels[0][i]] < 0)
					of[levels[0][i]] = i;
			for (i = 0; i < 256; i++) {
				l = levels[0][i] - EDGE_DARKER;
				if (l < 0)
					l = 0;
				for (j = 0; j <= 16; j++) {	/* (the nearest level there's a color of) */
					if (l - j >= 0 && of[l - j] >= 0) { darker[i] = of[l - j]; break; }
					if (l + j < levels[0][i] && of[l + j] >= 0) { darker[i] = of[l + j]; break; }
				}
				if (j > 16)
					darker[i] = i;
			}
		}
	}
	if ((uint8_t)pal >= MAXPALS)
		pal = 0;
	for (i = 0; i < 256; i++) {
		level[i] = levels[(uint8_t)pal][i];
#if LODETAIL
		lev[i] = level[i] * 4;
		levw[2 * i] = level[i] * 17 * 8;
		levw[2 * i + 1] = level[i] * 8;
#else
		lev[2 * i] = level[i] * 17 * 4;
		lev[2 * i + 1] = level[i] * 4;
#endif
	}
	memset(_s_shown, 0xff, sizeof(_s_shown));	/* (every block again) */
#if LODETAIL
	memset(_s_shown2, 0xff, sizeof(_s_shown2));
#endif
}


static const uint8_t *I_MapScreens(void)
{
	int fd = open(MACPLUS_WAD_DIR "/SCREENS.BIN", O_RDONLY);
	void *p;

	if (fd < 0)
		return NULL;
	p = mmap(NULL, 3 * 60 * 320, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	return p == MAP_FAILED ? NULL : p;
}


void I_InitGraphicsHardwareSpecificCode(void)
{
	static const uint8_t bayer[4][4] = {
		{  0,  8,  2, 10 },
		{ 12,  4, 14,  6 },
		{  3, 11,  1,  9 },
		{ 15,  7, 13,  5 } };
	struct fb_fix_screeninfo fix;
	int fd = open("/dev/fb0", O_RDWR), a, b, y, x;

	if (fd < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0)
		I_Error("No screen (/dev/fb0)");
	fb = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (fb == MAP_FAILED)
		I_Error("Can't map the screen");
	memset(fb, 0xff, 342 * FB_STRIDE);		/* (black round it, as Doom's) */

	for (a = 0; a <= 16; a++)			/* (level l: l of the 16 white) */
		for (b = 0; b <= 16; b++)
			for (y = 0; y < 4; y++) {
				uint8_t v = 0;

				for (x = 0; x < 4; x++) {
					if (bayer[y][x] >= a)
						v |= 0x80 >> x;
					if (bayer[y][x] >= b)
						v |= 0x08 >> x;
				}
				pair[a * 17 + b][y] = v;
				if (a == b)
					pats[a][y] = v;
			}
	for (a = 0; a <= 16; a++)
		for (b = 0; b <= 16; b++)
			for (y = 0; y < 4; y++)
				pairw[a * 17 + b][y] = pats[a][y] << 8 | pats[b][y];
	screens = I_MapScreens();

	I_ReloadPalette();
	I_UploadNewPalette(0);
	memset(_s_view, 0, sizeof(_s_view));
	memset(_s_text, 0, sizeof(_s_text));
	memset(text_changed, 1, sizeof(text_changed));
}


void I_ShutdownGraphics(void)
{
	// Do nothing
}


static int8_t newpal;


void I_SetPalette(int8_t p)
{
	newpal = p;
}


void V_SetSTPalette(void)
{
	// Do nothing
}


#define NO_PALETTE_CHANGE 100


/* a block's text cell: its glyph, white on black */
static void I_DrawGlyph(uint8_t *d, uint16_t c)
{
	const uint8_t *p = font8x8[c & 0xff];

	d[0 * FB_STRIDE] = ~p[0]; d[1 * FB_STRIDE] = ~p[1];
	d[2 * FB_STRIDE] = ~p[2]; d[3 * FB_STRIDE] = ~p[3];
	d[4 * FB_STRIDE] = ~p[4]; d[5 * FB_STRIDE] = ~p[5];
	d[6 * FB_STRIDE] = ~p[6]; d[7 * FB_STRIDE] = ~p[7];
}


/* DOOM's last words (I_Error's): on the screen, white on black -- DOOM is
 * the system (init), with no console to see them on */
void I_ShowError(const char *msg)
{
	int row = 2, col = 2;

	if (!fb) {
		struct fb_fix_screeninfo fix;
		int fd = open("/dev/fb0", O_RDWR);

		if (fd < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0)
			return;
		fb = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (fb == MAP_FAILED) {
			fb = NULL;
			return;
		}
	}
	memset(fb, 0xff, 342 * FB_STRIDE);
	for (; *msg && row < 40; msg++) {
		if (*msg == '\n' || col == 62) {
			row++;
			col = 2;
			if (*msg == '\n')
				continue;
		}
		I_DrawGlyph(fb + row * 8 * FB_STRIDE + col++, (uint8_t)*msg);
	}
}


/* the layers onto the screen: the blocks that changed */
void I_FinishUpdate(void)
{
	int bx, by;

	if (newpal != NO_PALETTE_CHANGE)
	{
		I_UploadNewPalette(newpal);
		newpal = NO_PALETTE_CHANGE;
	}

	if (raw_up >= 0 && screens)
	{				/* (a picture: it, and the text over it) */
		const uint8_t *pic = screens + raw_up * 60 * 320;

		for (by = 0; by < TEXTHEIGHT; by++)
		{
			uint8_t *row = fb + (FB_Y0 + by * 8) * FB_STRIDE + FB_X0;
			const uint16_t *t = &_s_text[by * TEXTWIDTH];

			for (bx = 0; bx < TEXTWIDTH; bx++, row++, t++)
			{
				int i = by * TEXTWIDTH + bx;

				if (raw_shown == raw_up && _s_shown_text[i] == *t)
					continue;
				_s_shown_text[i] = *t;
				if (*t & 0xff)
					I_DrawGlyph(row, *t);
				else
					for (int r = 0; r < 8; r++)
						row[r * FB_STRIDE] = pic[(by * 8 + r) * 60 + bx];
			}
		}
		raw_shown = raw_up;
		memset(_s_shown, 0xff, sizeof(_s_shown));	/* (the view: all again, after) */
		memset(text_changed, 1, sizeof(text_changed));
#if LODETAIL
		memset(_s_shown2, 0xff, sizeof(_s_shown2));
#endif
		return;
	}
	raw_shown = -1;

	/* each row of blocks: the view's (plusasm.S), then the text over it */
	for (by = 0; by < TEXTHEIGHT; by++)
	{
		uint8_t *row = fb + (FB_Y0 + by * 8) * FB_STRIDE + FB_X0;
		const uint16_t *t = &_s_text[by * TEXTWIDTH];
		uint16_t *wast = &_s_shown_text[by * TEXTWIDTH];

		if (text_changed[by])
		{		/* (its text: looked over again only when it changed) */
			int any = 0;

			for (bx = 0; bx < TEXTWIDTH && !any; bx++)
				any = t[bx] & 0xff;
			text_any[by] = any;
		}
#if LODETAIL
		if (!text_any[by])
		{		/* (no text: two blocks at a time) */
			if (!row_paired[by])
				memset(&_s_shown2[by * TEXTWIDTH / 2], 0xff, TEXTWIDTH / 2 * sizeof(uint32_t));
			row_paired[by] = 1;
			plus_blocks_lo2(row, &_s_view[by * 2 * VW], &_s_shown2[by * TEXTWIDTH / 2], TEXTWIDTH / 2, levw, &pairw[0][0]);
		}
		else
		{
			if (row_paired[by])
				memset(&_s_shown[by * TEXTWIDTH], 0xff, TEXTWIDTH * sizeof(uint16_t));
			row_paired[by] = 0;
			plus_blocks_lo(row, &_s_view[by * 2 * VW], t, &_s_shown[by * TEXTWIDTH], TEXTWIDTH, lev, &pats[0][0]);
		}
#else
		plus_blocks(row, &_s_view[by * 2 * VW], t, &_s_shown[by * TEXTWIDTH], TEXTWIDTH, lev, &pair[0][0]);
#endif
		if (text_changed[by])
		{
			for (bx = 0; bx < TEXTWIDTH; bx++)
				if (t[bx] != wast[bx])
				{
					if (t[bx] & 0xff)
						I_DrawGlyph(row + bx, t[bx]);
					wast[bx] = t[bx];
				}
			text_changed[by] = 0;
		}
	}
}


#define COLEXTRABITS (8 - 1)
#define COLBITS (8 + 1)


/* a column of a wall or a thing, its top and foot a little darker (not at
 * the view's edges, nor a sliver's: under 3, all of it) */
static void R_DrawColumnEdged(const draw_column_vars_t *dcvars)
{
	int16_t count = (dcvars->yh - dcvars->yl) + 1;

	if (count <= 0)
		return;

	const uint8_t *source = dcvars->source;
	const uint8_t *colormap = dcvars->colormap;
	uint8_t *dest = &_s_view[dcvars->yl * VW + dcvars->x];
	const uint16_t fracstep = dcvars->fracstep;
	uint16_t frac = (dcvars->texturemid >> COLEXTRABITS) + (dcvars->yl - CENTERY) * fracstep;

	raw_up = -1;
	plus_col(dest, source, colormap, (uint32_t)frac << (16 - COLBITS), (uint32_t)fracstep << (16 - COLBITS), count);
	if (count >= 3) {
		if (dcvars->yl > 0)
			*dest = darker[*dest];
		if (dcvars->yh < VIEWWINDOWHEIGHT - 1)
			dest[(count - 1) * VW] = darker[dest[(count - 1) * VW]];
	}
}


void R_DrawColumnSprite(const draw_column_vars_t *dcvars)
{
	R_DrawColumnEdged(dcvars);
}


void R_DrawColumnWall(const draw_column_vars_t *dcvars)
{
	R_DrawColumnEdged(dcvars);
}


void R_DrawColumnFlat(uint8_t color, const draw_column_vars_t *dcvars)
{
	int16_t count = (dcvars->yh - dcvars->yl) + 1;

	if (count <= 0)
		return;

	plus_flat(&_s_view[dcvars->yl * VW + dcvars->x], color, count);	/* (four a turn) */
}


#define FUZZCOLOR1 34
#define FUZZCOLOR2 148
#define FUZZCOLOR3 212
#define FUZZCOLOR4 246
#define FUZZTABLE 50

static const uint8_t fuzzcolors[FUZZTABLE] =
{
	FUZZCOLOR1,FUZZCOLOR2,FUZZCOLOR3,FUZZCOLOR4,FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR2,
	FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR4,FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR1,FUZZCOLOR2,
	FUZZCOLOR3,FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR4,FUZZCOLOR2,FUZZCOLOR4,FUZZCOLOR2,
	FUZZCOLOR1,FUZZCOLOR4,FUZZCOLOR2,FUZZCOLOR3,FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR1,FUZZCOLOR4,
	FUZZCOLOR3,FUZZCOLOR2,FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR4,FUZZCOLOR2,FUZZCOLOR1,
	FUZZCOLOR3,FUZZCOLOR4,FUZZCOLOR2,FUZZCOLOR4,FUZZCOLOR2,FUZZCOLOR1,FUZZCOLOR3,
	FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR4,FUZZCOLOR1,FUZZCOLOR3,FUZZCOLOR2,FUZZCOLOR1
};


void R_DrawFuzzColumn(const draw_column_vars_t *dcvars)
{
	int16_t count = (dcvars->yh - dcvars->yl) + 1;

	if (count <= 0)
		return;

	uint8_t *dest = &_s_view[dcvars->yl * VW + dcvars->x];

	static int16_t fuzzpos = 0;

	do
	{
		*dest = fuzzcolors[fuzzpos];
		dest += VW;

		fuzzpos++;
		if (fuzzpos >= FUZZTABLE)
			fuzzpos = 0;

	} while (--count);
}


void V_ClearViewWindow(void)
{
	raw_up = -1;
	memset(_s_view, 0, sizeof(_s_view));
}


void V_InitDrawLine(void)
{
	// Do nothing
}


void V_ShutdownDrawLine(void)
{
	// Do nothing
}


void V_DrawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
	int16_t dx = abs(x1 - x0);
	int16_t sx = x0 < x1 ? 1 : -1;

	int16_t dy = -abs(y1 - y0);
	int16_t sy = y0 < y1 ? 1 : -1;

	int16_t err = dx + dy;

	raw_up = -1;
	while (true)
	{
		if ((uint16_t)x0 < VW && (uint16_t)y0 < VH)
			_s_view[y0 * VW + x0] = color;

		if (x0 == x1 && y0 == y1)
			break;

		int16_t e2 = 2 * err;

		if (e2 >= dy)
		{
			err += dy;
			x0  += sx;
		}

		if (e2 <= dx)
		{
			err += dx;
			y0  += sy;
		}
	}
}


/* (the finale's background: the Neo Geo's, 8 x 8 cells of color, tiled) */
void V_DrawBackground(int16_t backgroundnum)
{
	const uint16_t *lump = W_GetLumpByNum(backgroundnum);

	raw_up = -1;
	for (int16_t y = 0; y < VH; y++)
		for (int16_t x = 0; x < VW; x++)
			_s_view[y * VW + x] = lump[((y >> 1) & 7) * 8 + ((x >> 1) & 7)] >> 8;
}


/* a full-screen picture: the title, the help, the intermission's map --
 * SCREENS.BIN's, in that order */
void V_DrawRawFullScreen(int16_t num)
{
	static const char *const names[3] = { "TITLEPIC", "HELP2", "WIMAP0" };
	const char __far *n = W_GetNameForNum(num);

	for (int i = 0; i < 3; i++)
		if (!strncmp(n, names[i], 8))
		{
			raw_up = i;
			return;
		}
}


void V_DrawCharacter(int16_t x, int16_t y, uint16_t color, char c)
{
	if ((uint16_t)x < TEXTWIDTH && (uint16_t)y < TEXTHEIGHT)
	{
		_s_text[y * TEXTWIDTH + x] = color | (uint8_t)c;
		text_changed[y] = 1;
	}
}


void V_DrawSTCharacter(int16_t x, int16_t y, uint16_t color, char c)
{
	V_DrawCharacter(x, y, color, c);
}


void V_DrawCharacterForeground(int16_t x, int16_t y, uint16_t color, char c)
{
	V_DrawCharacter(x, y, color, c);
}


void V_DrawString(int16_t x, int16_t y, uint16_t color, const char* s)
{
	while (*s)
		V_DrawCharacter(x++, y, color, *s++);
}


void V_DrawSTString(int16_t x, int16_t y, uint16_t color, const char* s)
{
	V_DrawString(x, y, color, s);
}


void V_ClearString(int16_t y, size_t len)
{
	for (size_t x = 0; x < len && x < TEXTWIDTH; x++)
		_s_text[y * TEXTWIDTH + x] = 0;
	if ((uint16_t)y < TEXTHEIGHT)
		text_changed[y] = 1;
}


void I_InitScreenPage(void)
{
	// Skip the first row and the last 5 rows
	memset(&_s_text[1 * TEXTWIDTH], 0, TEXTWIDTH * (TEXTHEIGHT - 1 - 5) * sizeof(uint16_t));
	memset(&text_changed[1], 1, TEXTHEIGHT - 1 - 5);
}


void I_InitScreenPages(void)
{
	memset(_s_text, 0, sizeof(_s_text));
	memset(text_changed, 1, sizeof(text_changed));
}


void wipe_StartScreen(void)
{
	I_InitScreenPages();
}


/* (no melt yet: the new screen, at once) */
void D_Wipe(void)
{
	I_FinishUpdate();
}


/* (Detail: Low, the view moving: r_draw.c drew the pairs of columns 0-1,
 * 4-5, ...; each copied over the pair after it) */
void I_DupColumns(void)
{
	uint16_t *p = (uint16_t *)_s_view;
	int y, i;

	for (y = 0; y < VH; y++, p += VW / 2)
		for (i = 0; i < VW / 2; i += 2)
			p[i + 1] = p[i];
}
