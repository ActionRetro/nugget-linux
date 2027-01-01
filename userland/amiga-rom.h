/*
 * Kickstart's graphics.library, called from Linux (the Amiga's desktop): the
 * blitter's fills and copies.
 *
 * The loader keeps a copy of exec's and graphics.library's bases (their
 * jump tables and variables) in the chip RAM the kernel leaves alone, and
 * ExecBase, at 4, points at its one (amiga/boot/stage2.c). The ROM's code
 * is still there; what it may be asked for is what needs no more of exec
 * than that: no memory, no signals, no semaphores. RectFill and BltBitMap
 * are so; Text isn't (1.3's hangs). Only 1.3's: the loader keeps no other's.
 *
 * Measured in FS-UAE, an A500 with fast RAM: 300 x 200 filled in 3-5 ms
 * (the 68000: 16), moved in 5-6 (37). (A program runs these itself: no MMU,
 * and the chips are anyone's. One at a time: the desktop only.)
 *
 * Each waits till the blitter's done: whoever draws next may be the 68000.
 */
#include <asm/a500.h>

struct rom_bitmap {			/* (graphics/gfx.h's BitMap) */
	u16 bytes_row, rows;
	u8 flags, depth;
	u16 pad;
	void *planes[8];
};
struct rom_rastport {			/* (graphics/rastport.h's: 100 bytes) */
	void *layer;
	struct rom_bitmap *bitmap;
	const u16 *pattern;
	void *tmpras, *areainfo, *gels;
	u8 mask, fg, bg, outline, mode;
	signed char pattern_rows;	/* (2 to this) */
	u16 flags;
	u8 rest[66];
};
enum { ROM_JAM1, ROM_JAM2, ROM_COMPLEMENT };

static u8 *rom_gfx;			/* GfxBase; NULL: none kept */
static struct rom_bitmap rom_scr, rom_band;
static struct rom_rastport rom_rp;
static int rom_band_y;			/* (the screen's row the band starts at) */

static long rom_call(int lvo, long d0, long d1, long d2, long d3, long d4, long d5,
		     long d6, long d7, const void *a0, void *a1, void *a2)
{
	struct { long d[8]; const void *a0; void *a1, *a2; void *fn, *base; } r = {
		{ d0, d1, d2, d3, d4, d5, d6, d7 }, a0, a1, a2, rom_gfx + lvo, rom_gfx };
	register long ret __asm__("d0");
	register void *rp __asm__("a0") = &r;

	__asm__ volatile ("movem.l %%d2-%%d7/%%a2-%%a6,-(%%sp)\n\t"
			  "move.l 44(%%a0),%%a3\n\tmove.l 48(%%a0),%%a6\n\t"
			  "movem.l (%%a0),%%d0-%%d7/%%a0-%%a2\n\t"
			  "jsr (%%a3)\n\t"
			  "movem.l (%%sp)+,%%d2-%%d7/%%a2-%%a6"
			  : "=d" (ret), "+a" (rp) : : "d1", "a1", "memory", "cc");
	return ret;
}

static void rom_wait(void)
{
	(void)CUSTOM(R_DMACONR);	/* (an older Agnus says it's done just after it's
					 * begun: the first look doesn't count) */
	while (CUSTOM(R_DMACONR) & 0x4000)
		;
}

/* all of it in b? The blitter writes wherever it's told, outside b too:
 * the chip RAM there is others' (the ROM's variables, the sound, the
 * floppies' track), and there's no MMU to stop it */
static int rom_in(const struct rom_bitmap *b, int x0, int y0, int x1, int y1)
{
	return x0 >= 0 && y0 >= 0 && x0 < x1 && y0 < y1 && x1 <= b->bytes_row * 8 && y1 <= b->rows;
}

/* BltBitMap: any bits, either way, overlapping too */
static void rom_copy(struct rom_bitmap *from, int sx, int sy, struct rom_bitmap *to,
		     int dx, int dy, int w, int h)
{
	if (!rom_in(from, sx, sy, sx + w, sy + h) || !rom_in(to, dx, dy, dx + w, dy + h))
		return;
	rom_call(-30, sx, sy, dx, dy, w, h, 0xC0, 0xff, from, to, NULL);
	rom_wait();
}

/* RectFill, the right and bottom edges not in it: pen 0 or 1; or COMPLEMENT;
 * or a pattern of 8 rows (u16s, in chip RAM or not), JAM2 or JAM1 */
static void rom_fill(struct rom_bitmap *b, int x0, int y0, int x1, int y1, int pen, int mode,
		     const u16 *pattern)
{
	if (!rom_in(b, x0, y0, x1, y1))
		return;
	rom_rp.bitmap = b;
	rom_rp.pattern = pattern;
	rom_rp.pattern_rows = pattern ? 3 : 0;
	/* (by the ROM's own calls, not the fields: they work out the blitter's
	 * minterms, kept in the RastPort -- else the last pen's are used) */
	if (rom_rp.fg != pen)
		rom_call(-342, pen, 0, 0, 0, 0, 0, 0, 0, NULL, &rom_rp, NULL);	/* SetAPen */
	if (rom_rp.mode != mode)
		rom_call(-354, mode, 0, 0, 0, 0, 0, 0, 0, NULL, &rom_rp, NULL);	/* SetDrMd */
	rom_call(-306, x0, y0, x1 - 1, y1 - 1, 0, 0, 0, 0, NULL, &rom_rp, NULL);
	rom_wait();
}

static void rom_open(void *screen, int stride, int rows)
{
	if (*(const unsigned long *)(A500_ROMLIBS_ADDR) != A500_ROMLIBS_MAGIC)
		return;
	rom_gfx = *(u8 *const *)(A500_ROMLIBS_ADDR + 4);
	rom_scr.bytes_row = rom_band.bytes_row = stride;
	rom_scr.rows = rows;
	rom_band.rows = A500_BAND_BYTES / stride;
	rom_scr.depth = rom_band.depth = 1;
	rom_scr.planes[0] = screen;
	rom_band.planes[0] = (void *)A500_BAND_ADDR;
	rom_call(-198, 0, 0, 0, 0, 0, 0, 0, 0, NULL, &rom_rp, NULL);	/* InitRastPort */
}
