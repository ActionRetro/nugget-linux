/*
 * DOOM on the 68030 Macs: the column and span drawing, Low and High
 * detail, set up as r_draw.c's (its own renamed R_DrawColumnLow_c,
 * R_DrawSpanLow_c, R_DrawColumn_c and R_DrawSpan_c by build-doom-030.sh,
 * and kept for what this can't do), the inner loops in drawasm.S. Low
 * detail's each pixel pair one word, from the colormaps' colors made words
 * (cmw: COLORMAP's 34 maps, each byte doubled -- made once); High detail's
 * a byte, through the colormap as it is.
 */
#include <stdlib.h>
#include "doomtype.h"
#include "m_fixed.h"
#include "r_defs.h"
#include "r_draw.h"
#include "r_main.h"
#include "r_state.h"

extern byte *ylookup[];
extern int columnofs[];

void R_DrawColumnLow_c(void);
void R_DrawSpanLow_c(void);
void col_high(byte *dest, int frac, int step, int count, const byte *src, const byte *colormap);
void span_high(byte *dest, unsigned pos, unsigned step, int count, const byte *src,
	       const byte *colormap);
void col_low(byte *dest, int frac, int step, int count, const byte *src, const unsigned short *cmw);
void span_low(byte *dest, unsigned pos, unsigned step, int count, const byte *src,
	      const unsigned short *cmw);

#define NMAPS	34			/* (COLORMAP: 32 lights, the invulnerable's, black) */
static unsigned short *cmw;
static const lighttable_t *cmw_of;

/* the colormap's words (NULL: it isn't one of COLORMAP's: the C does it) */
static const unsigned short *words(const lighttable_t *map)
{
	if (cmw_of != colormaps) {
		int i;

		free(cmw);
		cmw = malloc(NMAPS * 256 * sizeof(*cmw));
		cmw_of = colormaps;
		if (!cmw)
			return NULL;
		for (i = 0; i < NMAPS * 256; i++)
			cmw[i] = colormaps[i] * 0x0101;
	}
	if (!cmw || map < colormaps || map >= colormaps + NMAPS * 256)
		return NULL;
	return cmw + (map - colormaps);
}

void R_DrawColumnLow(void)
{
	const unsigned short *w;
	int count = dc_yh - dc_yl;

	if (count < 0)
		return;
	if (!(w = words(dc_colormap))) {
		R_DrawColumnLow_c();
		return;
	}
	col_low(ylookup[dc_yl] + columnofs[dc_x << 1], dc_texturemid + (dc_yl - centery) * dc_iscale,
		dc_iscale, count, dc_source, w);
}

void R_DrawSpanLow(void)
{
	const unsigned short *w;
	unsigned pos, step;

	if (!(w = words(ds_colormap))) {
		R_DrawSpanLow_c();
		return;
	}
	pos = ((ds_xfrac << 10) & 0xffff0000) | ((ds_yfrac >> 6) & 0x0000ffff);
	step = ((ds_xstep << 10) & 0xffff0000) | ((ds_ystep >> 6) & 0x0000ffff);
	span_low(ylookup[ds_y] + columnofs[ds_x1 << 1], pos, step, ds_x2 - ds_x1, ds_source, w);
}

/* High detail's: each pixel a byte, through the colormap as it is */
void R_DrawColumn(void)
{
	int count = dc_yh - dc_yl;

	if (count < 0)
		return;
	col_high(ylookup[dc_yl] + columnofs[dc_x], dc_texturemid + (dc_yl - centery) * dc_iscale,
		 dc_iscale, count, dc_source, dc_colormap);
}

void R_DrawSpan(void)
{
	unsigned pos, step;

	pos = ((ds_xfrac << 10) & 0xffff0000) | ((ds_yfrac >> 6) & 0x0000ffff);
	step = ((ds_xstep << 10) & 0xffff0000) | ((ds_ystep >> 6) & 0x0000ffff);
	span_high(ylookup[ds_y] + columnofs[ds_x1], pos, step, ds_x2 - ds_x1, ds_source, ds_colormap);
}
