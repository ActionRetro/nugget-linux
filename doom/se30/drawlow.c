/*
 * DOOM on the 68030 Macs: Low detail's column and span drawing, set up as
 * r_draw.c's (renamed R_DrawColumnLow_c and R_DrawSpanLow_c by
 * build-doom-030.sh, and kept for what this can't do), the inner loops in
 * drawasm.S: each pixel pair one word, from the colormaps' colors made
 * words (cmw: COLORMAP's 34 maps, each byte doubled -- made once).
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
