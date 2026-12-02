/*
 * The Macintosh ROM's own cursors (its CURS resources): 1 the I-beam, 2 the
 * crosshair, 3 the thick plus, 4 the wristwatch. Read where they are in the
 * ROM (no MMU: it's at 0x400000 for any program), as a Nano-X cursor.
 * 0 if the ROM hasn't it (the caller draws its own then).
 *
 * A CURS: 16 rows of ink, 16 of mask, then the hotspot (row, column). As
 * on the Mac: ink and mask black, mask alone white, neither clear.
 */
#ifndef ROMCURSOR_H
#define ROMCURSOR_H
#include <string.h>
#include "nano-X.h"
#include "nugget_rom.h"

#define ROMC_IBEAM	1
#define ROMC_CROSS	2
#define ROMC_PLUS	3
#define ROMC_WATCH	4

static GR_CURSOR_ID rom_cursor(int id)
{
	const unsigned char *r = NUGGET_ROM_BASE, *map, *tl, *t, *e, *c;
	unsigned long size = nugget_rom_size();
	const unsigned char *end = r + size;
	unsigned long m, offset;
	int i, j, nt;
	GR_BITMAP ink[16], mask[16];

#define RD16(p)	((p)[0] << 8 | (p)[1])
	m = (unsigned long)RD16(r + 0x1a) << 16 | RD16(r + 0x1c);
	/* (the resource map proper: 4 bytes on from where the header says) */
	if (size < 36 || m < 0x100 || m > size - 36)
		return 0;
	map = r + m + 4;
	if (RD16(map + 24) > end - map - 2)
		return 0;
	tl = map + RD16(map + 24);
	nt = RD16(tl) + 1;
	for (i = 0; i < nt && i < 64; i++) {
		if (2 + 8 * (i + 1) > end - tl)
			break;
		t = tl + 2 + 8 * i;
		if (memcmp(t, "CURS", 4))
			continue;
		for (j = 0; j <= RD16(t + 4); j++) {
			offset = RD16(t + 6) + 12 * j;
			if (offset + 8 > (unsigned long)(end - tl))
				break;
			e = tl + offset;
			if (RD16(e) != id)
				continue;
			offset = (unsigned long)e[5] << 16 | RD16(e + 6);
			if (offset + 68 > (unsigned long)(end - r))
				return 0;
			c = r + offset;
			for (m = 0; m < 16; m++) {
				ink[m] = RD16(c + 2 * m);
				mask[m] = RD16(c + 32 + 2 * m) | ink[m];
			}
			return GrNewCursor(16, 16, RD16(c + 66), RD16(c + 64), WHITE, BLACK,
					   ink, mask);
		}
	}
	return 0;
#undef RD16
}
#endif
