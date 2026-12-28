/*
 * stage2.c: the 68030 Macs' stage 2 (mac030/boot: the SE/30, the Mac TV), run by bb.S with the
 * Mac ROM still going. It asks the ROM what mainline Linux's Mac support
 * wants from its booter (Penguin's job, under Mac OS): the machine (Gestalt
 * 'mach'), the memory, the screen (the main GDevice's PixMap: its address,
 * depth, row bytes, size), the SCC, the ROM, the time -- and shows them, so
 * a photo of the screen says what it found. Then it reads the kernel (the
 * payload after stage 2) with the ROM's _Read, writes the bootinfo, and
 * goes (start.S's go_linux): the ROM, the MMU and the caches off, the
 * kernel at KERNEL_ADDR, the bootinfo at its _end.
 */
#include "layout.h"
#include "font8x16.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define LM8(a)	(*(volatile u8 *)(a))
#define LM16(a)	(*(volatile u16 *)(a))
#define LM32(a)	(*(volatile u32 *)(a))

extern u8 s2_hdr[];
void go_linux(const u32 *g);
void go_linux40(const u32 *g);

static u32 hdr32(int off) { return *(u32 *)(s2_hdr + off); }
static u16 hdr16(int off) { return *(u16 *)(s2_hdr + off); }

/* ---- the screen, as the ROM left it ---- */

static u8 *scr;
static int scr_row, scr_depth, scr_w, scr_h;

static u32 pm_base;			/* (the PixMap's own, as shown) */

/*
 * The screen through ScrnBase and ScreenRow, as bb.S's blocks are drawn
 * (BMOW's SE/30 ROM, in 24-bit mode with 128 MB: drawing through the main
 * PixMap's address was a bus error) -- its depth, row and size from the
 * PixMap when that's the same screen (its low 24 bits the same).
 */
static void screen_find(void)
{
	u32 gd = LM32(0x8A4);			/* MainDevice: a GDHandle */

	scr = (u8 *)LM32(0x824);		/* ScrnBase, ScreenRow: 1 bit */
	scr_row = LM16(0x106);
	scr_depth = 1;
	scr_w = scr_row * 8 > 640 ? 640 : scr_row * 8;
	scr_h = scr_row == 64 ? 342 : 480;
	if (gd && LM32(gd)) {
		u32 pmh = LM32(LM32(gd) + 22);	/* gdPMap: a PixMapHandle */
		u32 pm = pmh ? LM32(pmh) : 0;

		if (pm) {
			pm_base = LM32(pm);
			if (((pm_base ^ (u32)scr) & 0xFFFFFF) == 0) {
				scr_row = LM16(pm + 4) & 0x3FFF;
				scr_h = (short)LM16(pm + 10) - (short)LM16(pm + 6);
				scr_w = (short)LM16(pm + 12) - (short)LM16(pm + 8);
				scr_depth = LM16(pm + 32);
			}
		}
	}
}

/* a pixel, black (k) or white */
static void pset(int x, int y, int k)
{
	u8 *row = scr + y * scr_row;

	if (x < 0 || y < 0 || x >= scr_w || y >= scr_h)
		return;
	switch (scr_depth) {
	case 16:
		((u16 *)row)[x] = k ? 0 : 0x7FFF;
		break;
	case 32:
		((u32 *)row)[x] = k ? 0 : 0x00FFFFFF;
		break;
	default: {			/* (indexed: 0 white, all ones black) */
		int d = scr_depth, bit = x * d, sh = 8 - d - (bit & 7);
		u8 m = ((1 << d) - 1) << sh;

		row[bit >> 3] = (row[bit >> 3] & ~m) | (k ? m : 0);
	}
	}
}

#define CW	8
#define CH	16
#define TX0	24		/* the text's left, its first line's top */
#define TY0	24
static int cx, cy;		/* (the cursor, in cells) */

static void putch(int c)
{
	int r, b;

	if (c == '\n') {
		cx = 0;
		cy++;
		return;
	}
	for (r = 0; r < CH; r++) {
		u8 g = font8x16[(c & 0xFF) * CH + r];

		for (b = 0; b < CW; b++)
			pset(TX0 + cx * CW + b, TY0 + cy * CH + r, g & (0x80 >> b));
	}
	cx++;
}

static void puts_(const char *s)
{
	while (*s)
		putch(*s++);
}

static void putdec(u32 v)
{
	char t[12];
	int k = 0;

	do
		t[k++] = '0' + v % 10;
	while (v /= 10);
	while (k)
		putch(t[--k]);
}

/*
 * The Plus's boot screen (floppy/stage2.c's: white, the penguin and the
 * name, a bar and a line under it), its 512 x 342 centered on this screen
 * (the SE/30's: all of it). The kernel goes on with the bar and the line
 * (macfb.c's nug_boot_status: the same places).
 */
#include "font6x11.h"
#include "icon.h"

#define BAR_Y		220
#define BAR_H		10
#define BAR_X0		11	/* in bytes of the Plus's 64: pixels 88..423 */
#define BAR_X1		53
#define MSG_Y		242
#define PENGUIN_Y	97
#define NAME_Y		141
static int ox, oy;		/* (the Plus's screen's corner on this one) */
static int bar_done;		/* (bytes of the bar filled) */

/* the Plus's row y, bytes x0 to x1, as v */
static void prow(int y, int x0, int x1, u8 v)
{
	int x;

	for (x = x0 * 8; x < x1 * 8; x++)
		pset(ox + x, oy + y, v & (0x80 >> (x & 7)));
}

/* a line in the 6x11 font, each letter in 8 pixels, centered */
static void plus_text(int y, const char *s)
{
	int len = 0, x, i, r;

	while (s[len])
		len++;
	for (r = y - 2; r < y + 13; r++)
		prow(r, 0, 64, 0);
	for (i = 0, x = (64 - len) / 2; i < len; i++, x++)
		for (r = 0; r < 11; r++) {
			u8 g = font6x11[11 * (u8)s[i] + r] >> 1;
			int b;

			for (b = 0; b < 8; b++)
				if (g & (0x80 >> b))
					pset(ox + x * 8 + b, oy + y + r, 1);
		}
}

static void plus_screen(void)
{
	int y, x;

	ox = (scr_w - 512) / 2;
	oy = (scr_h - 342) / 2;
	(void)icon_mask;
	for (y = 0; y < 32; y++)
		for (x = 0; x < 32; x++)
			if (icon_data[y] & (0x80000000u >> x))
				pset(ox + 240 + x, oy + PENGUIN_Y + y, 1);
	plus_text(NAME_Y, "NUGGET LINUX");
	plus_text(MSG_Y, "LOADING");
	prow(BAR_Y - 2, BAR_X0 - 1, BAR_X1 + 1, 0xff);
	prow(BAR_Y + BAR_H + 1, BAR_X0 - 1, BAR_X1 + 1, 0xff);
	for (y = BAR_Y - 1; y <= BAR_Y + BAR_H; y++) {
		prow(y, BAR_X0 - 1, BAR_X0, 0x01);
		prow(y, BAR_X1, BAR_X1 + 1, 0x80);
	}
}

/* the bar filled to num/den (what's new of it), pattern on odd rows: the
 * read's striped as the Plus's */
static void plus_bar(u32 num, u32 den, u8 pattern)
{
	int width = BAR_X1 - BAR_X0, n = den ? (int)((unsigned long long)num * width / den) : width, y;

	if (n > width)
		n = width;
	if (n <= bar_done)
		return;
	for (y = BAR_Y; y < BAR_Y + BAR_H; y++)
		prow(y, BAR_X0 + bar_done, BAR_X0 + n, (y & 1) ? pattern : 0xff);
	bar_done = n;
}

static void plus_bar_empty(void)
{
	int y;

	for (y = BAR_Y; y < BAR_Y + BAR_H; y++)
		prow(y, BAR_X0, BAR_X1, 0);
	bar_done = 0;
}

static void halt(const char *why)
{
	puts_("\nStopped: ");
	puts_(why);
	for (;;)
		;
}

/* ---- the ROM ---- */

/*
 * Gestalt, if the ROM has it -- not the SE/30's (1989: it came with System
 * 6.0.4), whose ROM called _Unimplemented, a Sad Mac (0F/0C): its OS trap
 * ($A1AD) the same as _Unimplemented's ($A89F, the toolbox table's), it's
 * missing. (The Mac II family's tables: OS at 0x400, toolbox at 0xE00.)
 */
static int has_gestalt(void)
{
	return LM32(0x400 + 0xAD * 4) != LM32(0xE00 + 0x9F * 4);
}

/*
 * Interrupts: off while stage 2 draws and works, on only for the ROM's
 * calls and waits (on BMOW's SE/30 ROM something on a timer -- its RAM or
 * ROM disk prompt's? -- crashed stage 2 as it drew, a bus error).
 */
static u16 sr_on;

static void ints_off(void)
{
	__asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=m"(sr_on) : : "memory");
}

static void ints_on(void)
{
	__asm__ volatile("move.w %0,%%sr" : : "m"(sr_on) : "memory");
}

static u32 gestalt(u32 sel, int *err)
{
	register u32 d0 __asm__("d0") = sel;
	register u32 a0 __asm__("a0");

	u32 r, e;

	ints_on();
	__asm__ volatile(".short 0xA1AD" : "+d"(d0), "=a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	r = a0;			/* (out of A0 and D0 first: ints_off's own code
				 * may use them -- the LC II's machine was an address) */
	e = d0;
	ints_off();
	*err = (short)e;
	return r;
}

/* _Read: n bytes from the boot volume's byte off into buf; 0, or the error */
static int rom_read(u32 off, void *buf, u32 n)
{
	u8 pb[50] __attribute__((aligned(2)));
	register void *a0 __asm__("a0") = pb;
	register u32 d0 __asm__("d0");
	int i;

	for (i = 0; i < 50; i++)
		pb[i] = 0;
	*(u16 *)(pb + 22) = hdr16(S2_DRIVE);		/* ioVRefNum */
	*(u16 *)(pb + 24) = hdr16(S2_REFNUM);		/* ioRefNum */
	*(u32 *)(pb + 32) = (u32)buf;			/* ioBuffer */
	*(u32 *)(pb + 36) = n;				/* ioReqCount */
	*(u16 *)(pb + 44) = 1;				/* fsFromStart */
	*(u32 *)(pb + 46) = off;			/* ioPosOffset */
	u32 e;

	ints_on();
	__asm__ volatile(".short 0xA002" : "=d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	e = d0;
	ints_off();
	return (short)e;
}

/* _Write, as rom_read: whole blocks, from the payload's start (the card
 * ROM's copy, ppc_boot) */
static int rom_write(u32 off, const void *buf, u32 n)
{
	u8 pb[50] __attribute__((aligned(2)));
	register void *a0 __asm__("a0") = pb;
	register u32 d0 __asm__("d0");
	int i;

	for (i = 0; i < 50; i++)
		pb[i] = 0;
	*(u16 *)(pb + 22) = hdr16(S2_DRIVE);
	*(u16 *)(pb + 24) = hdr16(S2_REFNUM);
	*(u32 *)(pb + 32) = (u32)buf;
	*(u32 *)(pb + 36) = n;
	*(u16 *)(pb + 44) = 1;
	*(u32 *)(pb + 46) = off;
	u32 e;

	ints_on();
	__asm__ volatile(".short 0xA003" : "=d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	e = d0;
	ints_off();
	return (short)e;
}

static u32 read_tc(void)
{
	u32 v;

	__asm__ volatile("pmove %%tc,%0" : "=m"(v));
	return v;
}

/*
 * The ROM's MMU (on in its 24-bit mode on the 030 Macs, and in the BMOW
 * ROM's 32-bit: RAM's banks made one run, the screen where 24 bits reach):
 * a logical address's physical one, the tables walked here, from the root
 * pointer -- short (4-byte) or long (8-byte) descriptors, as each table's
 * pointer says (the LC II's ROM's long: PTEST's last descriptor read as a
 * short one gave nonsense), a page or an early-terminated table entry, the
 * logical address's rest added. TT0/TT1 first: what they match, as is.
 * -1: not mapped.
 */
static u32 tc, crp[2], tt[2];

/*
 * A 68040 (CPUFlag 4: the LC/Performa 575's, a Quadra's): its MMU's own
 * registers (movec; pmove is an F-line trap there), its PTESTR doing the
 * walk (MMUSR: the page's physical address, R resident, T a transparent
 * window's), DTT0 the window for a physical read. Its data cache copies
 * back: pushed (cpusha) before the ROM's tables are read past it.
 */
static int c040;
static u32 tc40, dtt40;

static u32 ptest40(u32 la)
{
	u32 sr;

	__asm__ volatile(".chip 68040\n\tmoveq #5,%%d1\n\tmovec %%d1,%%dfc\n\tptestr (%1)\n\t"
			 "movec %%mmusr,%0\n\t.chip 68030" : "=d"(sr) : "a"(la) : "d1");
	return sr;
}

static u32 phys_of40(u32 la)
{
	u32 sr, page = tc40 & 0x4000 ? 0x1FFF : 0xFFF;	/* (P: 8 KB pages) */

	if (!(tc40 & 0x8000))
		return la;
	sr = ptest40(la);
	if (sr & 2)			/* (T: a transparent window's, as is) */
		return la;
	if (!(sr & 1))			/* (R: not resident) */
		return 0xFFFFFFFF;
	return (sr & ~page) | (la & page);
}

/*
 * A long at physical pa, through a transparent translation window (TT0,
 * its 16 MB, all function codes, cache inhibited) for the one read: the
 * ROM's tables are physical addresses, and with BMOW's ROM and 128 MB
 * they weren't where those are with the MMU on (a bus error). Interrupts
 * are off (ints_off) while stage 2 works: nothing else runs meanwhile.
 */
static u32 phys_read(u32 pa)
{
	u32 v, win = (pa & 0xFF000000) | 0x8507, old = tt[0];

	if (c040) {	/* (DTT0: E, any FC, cache inhibited, serialized) */
		win = (pa & 0xFF000000) | 0xC040;
		__asm__ volatile(".chip 68040\n\tmovec %2,%%dtt0\n\tmove.l (%1),%0\n\t"
				 "movec %3,%%dtt0\n\t.chip 68030"
				 : "=&d"(v) : "a"(pa), "d"(win), "d"(dtt40) : "memory");
		return v;
	}

	__asm__ volatile("pmove %2,%%tt0\n\tmove.l (%1),%0\n\tpmove %3,%%tt0"
			 : "=&d"(v) : "a"(pa), "m"(win), "m"(old) : "memory");
	return v;
}

static void phys_write(u32 pa, u32 v)
{
	u32 win = (pa & 0xFF000000) | 0x8507, old = tt[0];

	if (c040) {
		win = (pa & 0xFF000000) | 0xC040;
		__asm__ volatile(".chip 68040\n\tmovec %2,%%dtt0\n\tmove.l %0,(%1)\n\t"
				 "movec %3,%%dtt0\n\t.chip 68030"
				 : : "d"(v), "a"(pa), "d"(win), "d"(dtt40) : "memory");
		return;
	}

	__asm__ volatile("pmove %2,%%tt0\n\tmove.l %0,(%1)\n\tpmove %3,%%tt0"
			 : : "d"(v), "a"(pa), "m"(win), "m"(old) : "memory");
}

/*
 * The RAM the ROM doesn't map (BMOW's SE/30 ROM in 24-bit mode: 8 MB of
 * 128), found physically: every megabyte from..to given a tag of its own
 * (what was there kept), then each read back -- a megabyte whose tag isn't
 * its own, a mirror; one that bus-errors (start.S's probe_berr, for the
 * while), none. Then all put back. Returns how far from `from` it's RAM.
 */
extern volatile u32 probe_err;
void probe_vec(int on);

#define PROBE_MAX	512
static u32 probe_old[PROBE_MAX];

static u32 ram_run(u32 from, u32 to)
{
	u32 a, n = 0, i, ok;

	probe_vec(1);
	for (a = from; a < to && n < PROBE_MAX; a += 0x100000, n++) {
		probe_err = 0;
		probe_old[n] = phys_read(a + 0x100);
		phys_write(a + 0x100, 0x4E554700 ^ a);
		if (probe_err)
			break;
	}
	for (i = 0; i < n; i++) {
		probe_err = 0;
		ok = phys_read(from + i * 0x100000 + 0x100) == (0x4E554700 ^ (from + i * 0x100000));
		if (!ok || probe_err)
			break;
	}
	ok = i;
	while (n--) {
		probe_err = 0;
		phys_write(from + n * 0x100000 + 0x100, probe_old[n]);
	}
	probe_vec(0);
	return ok * 0x100000;
}

static u32 phys_of(u32 la)
{
	u32 rest, table, d, a, mask;
	int is, left, lvl, ti, dt, i;

	if (c040)
		return phys_of40(la);
	if (!(tc & 0x80000000))
		return la;
	for (i = 0; i < 2; i++)		/* (E, and the top byte under its mask) */
		if ((tt[i] & 0x8000) && !(((la >> 24) ^ (tt[i] >> 24)) & ~(tt[i] >> 16) & 0xFF))
			return la;
	is = (tc >> 16) & 15;
	rest = is ? la << is : la;	/* (the bits the levels use, at the top) */
	left = 32 - is;
	dt = crp[0] & 3;
	table = crp[1] & ~0xF;
	for (lvl = 0; lvl < 4; lvl++) {
		ti = (tc >> (12 - 4 * lvl)) & 15;
		if (!ti || dt < 2)
			break;
		i = rest >> (32 - ti);
		if (dt == 2) {
			d = phys_read(table + i * 4);
			a = d;
		} else {
			d = phys_read(table + i * 8);
			a = phys_read(table + i * 8 + 4);
		}
		rest <<= ti;
		left -= ti;
		dt = d & 3;
		if (dt == 0)
			return 0xFFFFFFFF;
		if (dt == 1) {			/* (a page, or early termination) */
			mask = left >= 32 ? 0xFFFFFFFF : (1u << left) - 1;
			return (a & 0xFFFFFF00 & ~mask) | (la & mask);
		}
		table = a & ~0xF;
	}
	return 0xFFFFFFFF;
}

/* from a to b, each page the same with the MMU off? */
static int identity(u32 a, u32 b)
{
	for (a &= ~0x7FFF; a < b; a += 0x8000)
		if (phys_of(a) != a)
			return 0;
	return 1;
}

static u32 read_cacr(void)
{
	u32 v;

	__asm__ volatile("movec %%cacr,%0" : "=d"(v));
	return v;
}

/* _SlotManager (selector sel) or _Control, A0 a parameter block; D0 back
 * (each trap word in its own asm: no code written to run -- the 040's
 * instruction cache) */
static short rom_pb(u16 trap, void *pb, u32 sel)
{
	register void *a0 __asm__("a0") = pb;
	register u32 d0 __asm__("d0") = sel;
	short r;

	ints_on();
	/* (D0 copied out in the asm itself: kept only in its register
	 * variable, GCC handed back its copy of sel -- every call's answer
	 * its own selector) */
	if (trap == 0xA06E)
		__asm__ volatile(".short 0xA06E\n\tmove.w %%d0,%0" : "=&g"(r), "+d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	else
		__asm__ volatile(".short 0xA004\n\tmove.w %%d0,%0" : "=&g"(r), "+d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	ints_off();
	return r;
}

/*
 * The screen's depth (the DAFB Macs: the LC/Performa 475 and 575, the
 * Quadra 605 -- 640 x 480, at 8 bits for the color desktop; 1 bit, the
 * desktop's before, as before), as Mac OS sets it: the mode's parameters
 * from the video's declaration ROM (the Slot Manager: the driver's slot
 * and sResource from its DCE, the sResource's entry 0x80 + log2 of the
 * depth -- 0x80 1 bit, 0x83 8 -- and its mVidParams, a VPBlock:
 * rows' length at 4, bounds at 6, pixel size at 32 -- DAFB's rows 1,024
 * bytes apart at any depth), then the driver's cscSetMode
 * (_Control 2) to that mode, its page's address as it answers, and at 1
 * bit the colors 0 white, 1 black (cscSetEntries, 3). (QuickDraw's SetDepth answered
 * nonsense this early; DAFB's own stride register read back 0 in MAME.)
 * Left as it was if any of that fails: depth_err says where.
 */
static short depth_err = 1;		/* (0 done; else the step that failed) */
static u32 depth_vp;			/* (VERBOSE: the VPBlock, shown) */
static short scr_ref;			/* (the driver's: screen_pal8's) */

/*
 * depth 8 (the LC 575's color desktop) as 1: the mode 0x83, eightBitMode
 * (0x80 + log2 of the depth), its colors left the ROM's while stage 2
 * draws (0 white, all ones black: pset's) -- screen_pal8 sets ours last.
 */
static void screen_mode(int depth)
{
	int log2d = depth == 8 ? 3 : 0;
	u32 gd = LM32(0x8A4), dce, vp;
	short ref;
	u8 sp[56] __attribute__((aligned(2)));
	u8 cp[50] __attribute__((aligned(2)));
	int i, rb, w, h;
	struct {
		u16 mode;
		u32 data;
		u16 page;
		u32 base;
	} __attribute__((packed, aligned(2))) pi = { 0x80, 0, 0, 0 };	/* (not all 0: a memset, none here) */
	static u16 ct[2][4] __attribute__((aligned(2))) = { { 0, 0xFFFF, 0xFFFF, 0xFFFF }, { 1, 0, 0, 0 } };
	struct {
		u32 table;
		u16 start, count;
	} __attribute__((packed, aligned(2))) se = { 0, 0, 1 };	/* (count: entries - 1) */

	pi.mode = 0x80 + log2d;
	if (!gd || !LM32(gd))
		return;
	ref = LM16(LM32(gd));				/* gdRefNum */
	if (scr_depth == depth) {			/* (so already: its colors still ours) */
		scr_ref = ref;
		depth_err = 0;
		return;
	}
	depth_err = 2;
	dce = LM32(0x11C) + 4 * (-ref - 1);		/* (UTableBase: its DCtlHandle) */
	dce = LM32(dce) ? LM32(LM32(dce)) : 0;
	if (!dce)
		return;
	for (i = 0; i < 56; i++)
		sp[i] = 0;
	sp[49] = LM8(dce + 40);				/* spSlot: dCtlSlot */
	sp[50] = LM8(dce + 41);				/* spID: dCtlSlotId */
	sp[51] = LM8(dce + 50);				/* spExtDev: dCtlExtDev */
	depth_err = 3;
	if (rom_pb(0xA06E, sp, 0x16)) {	/* sRsrcInfo: its spsPointer */
		/* (else the slot's first video sResource: sNextTypeSRsrc, by
		 * category catDisplay 3, type typVideo 1 -- MAME's LC 575 had
		 * no sResource at its driver's dCtlSlotId) */
		u8 slot = sp[49];

		for (i = 0; i < 56; i++)
			sp[i] = 0;
		sp[49] = slot;
		*(u16 *)(sp + 40) = 3;			/* spCategory */
		*(u16 *)(sp + 42) = 1;			/* spCType */
		sp[48] = 3;				/* spTBMask: those two */
		depth_err = 9;
		if (rom_pb(0xA06E, sp, 0x15) || sp[49] != slot)	/* sNextTypeSRsrc */
			return;
	}
	sp[50] = 0x80 + log2d;				/* (the mode's sResource) */
	depth_err = 4;
	if (rom_pb(0xA06E, sp, 6))			/* sFindStruct */
		return;
	sp[50] = 1;					/* mVidParams */
	depth_err = 5;
	if (rom_pb(0xA06E, sp, 5))			/* sGetBlock: spResult, a copy */
		return;
	vp = *(u32 *)sp;
	depth_vp = vp;
	depth_err = 6;
	if (!vp)
		return;
	if (LM16(vp + 32) != depth && LM16(vp + 36) == depth)	/* (its length first, if it's kept) */
		vp += 4;
	rb = LM16(vp + 4) & 0x3FFF;			/* vpRowBytes */
	h = (short)LM16(vp + 10) - (short)LM16(vp + 6);	/* vpBounds */
	w = (short)LM16(vp + 12) - (short)LM16(vp + 8);
	depth_err = 7;
	if (LM16(vp + 32) != depth || rb < w * depth / 8 || w < 320 || h < 200)	/* vpPixelSize */
		return;
	for (i = 0; i < 50; i++)
		cp[i] = 0;
	*(u16 *)(cp + 24) = ref;			/* ioCRefNum */
	*(u16 *)(cp + 26) = 2;				/* csCode: cscSetMode */
	*(u32 *)(cp + 28) = (u32)&pi;			/* csParam: its VDPageInfo */
	depth_err = 8;
	if (rom_pb(0xA004, cp, 0) || !pi.base)		/* _Control */
		return;
	if (depth == 1) {
		se.table = (u32)ct;
		*(u16 *)(cp + 26) = 3;			/* cscSetEntries */
		*(u32 *)(cp + 28) = (u32)&se;
		rom_pb(0xA004, cp, 0);
	}
	scr_ref = ref;
	scr = (u8 *)pi.base;
	scr_row = rb;
	scr_w = w;
	scr_h = h;
	scr_depth = depth;
	*(u32 *)0x824 = (u32)scr;			/* (ScrnBase, ScreenRow: as it is now) */
	*(u16 *)0x106 = rb;
	depth_err = 0;
}

#include "../../userland/nugpal8.h"	/* (pal8: the desktop's colors) */

/*
 * At 8 bits, last thing before Linux: the colors the color desktop's
 * (pal8: the console's 16 as the kernel sets them, a 6 x 6 x 6 cube, each
 * color's inverse at 255 less its index) -- set
 * by the ROM's driver (cscSetEntries: DAFB's palette its own way), the
 * loading screen's bytes inverted to look the same in them.
 */
/*
 * The Display settings (Settings' Display page): 512 bytes at the end of
 * stage 2's 64 KB, read in with it -- "NugPrefs", a version, then flags:
 * DP_GAMMA the card's own gamma correction kept (the default: off, a
 * straight table -- the darks as dark as on the built-in screens), DP_MONO
 * black and white (bit 0, once "gamma off", no longer used). NugDesk writes them (nugget.prefs=: where, on the boot
 * volume); they're taken at the next start. None there, or zeros: the
 * defaults. What was done is passed on too (nugget.disp=), and that the
 * screen can show 256 colors (nugget.color=1).
 */
#define PREFS_OFF	0xFE00
#define DP_MONO		2
#define DP_GAMMA	4
#define DP_ASKED	0x10		/* (nugget.disp='s: black and white asked for) */
static u8 disp_did;			/* (DP_ flags: as done) */
static u8 disp_lin;			/* (the straight table set) */
static short mono_err;			/* (its depth_err: nugget.setdepth='s high byte) */
static u8 disp_color;			/* (the screen's 256 colors to be had) */

static short disp_wanted = -1;	/* (read once, first: the block's 64 KB isn't kept --
				 * gone by screen_pal8's time) */

static u8 disp_want(void)
{
	const u8 *p = s2_hdr + PREFS_OFF;
	const char *m = "NugPrefs";
	int i;

	if (disp_wanted >= 0)
		return disp_wanted;
	disp_wanted = 0;
	for (i = 0; i < 8; i++)
		if (p[i] != (u8)m[i])
			return 0;
	return disp_wanted = p[8] == 1 ? p[9] : 0;
}

/* (" nugget.prefs=... nugget.disp=.. nugget.color=1", at line[n]: its new n) */
static u32 disp_args(char *line, u32 n, u32 max)
{
	const char *t;
	u32 v;
	int k, sh, part;

	for (part = 0; part < 3; part++) {
		if (part == 2 && !disp_color)
			break;
		t = part == 0 ? " nugget.prefs=" : part == 1 ? " nugget.disp=" : " nugget.color=1";
		for (k = 0; t[k] && n < max - 1; k++)
			line[n++] = t[k];
		if (part == 2)
			break;
		v = part == 0 ? hdr32(S2_OFF) + PREFS_OFF :
		    disp_did | ((disp_want() & DP_GAMMA) || (scr_depth == 8 && !disp_lin) ? DP_GAMMA : 0);
		for (sh = part == 0 ? 28 : 4; sh >= 0 && n < max - 1; sh -= 4)
			line[n++] = "0123456789abcdef"[(v >> sh) & 15];
	}
	line[n] = 0;
	return n;
}

/* Display's "Correct colors for the monitor" off (the default): the card's gamma a
 * straight table (cscSetGamma, before cscSetEntries: the colors go through
 * it as they're set). Once, after screen_mode -- before the command line's
 * nugget.disp= is written. */
static void screen_gamma(void)
{
	static u8 done;
	u8 cp[50] __attribute__((aligned(2)));
	volatile u8 *z = cp;
	int i;

	if (done || scr_depth != 8 || !scr_ref)
		return;
	done = 1;
	for (i = 0; i < 50; i++)
		z[i] = 0;
	*(u16 *)(cp + 24) = scr_ref;			/* ioCRefNum */
	if (!(disp_want() & DP_GAMMA)) {		/* (the card's gamma off: */
		static u16 gtab[6 + 128] __attribute__((aligned(2)));
		static u32 gt;				/*  cscSetGamma, a straight */
		volatile u8 *gd = (u8 *)(gtab + 6);	/*  GammaTbl -- not NIL, */
							/*  which older drivers refuse) */
		gtab[0] = 0, gtab[1] = 0, gtab[2] = 0;	/* gVersion, gType, gFormulaSize */
		gtab[3] = 1, gtab[4] = 256, gtab[5] = 8;	/* gChanCnt, gDataCnt, gDataWidth */
		for (i = 0; i < 256; i++)
			gd[i] = i;
		gt = (u32)gtab;
		*(u16 *)(cp + 26) = 4;
		*(u32 *)(cp + 28) = (u32)&gt;
		if (!rom_pb(0xA004, cp, 0))
			disp_lin = 1;
	}
}

static void screen_pal8(void)
{
	static u16 ct[256][4] __attribute__((aligned(2)));
	u8 cp[50] __attribute__((aligned(2)));
	struct {
		u32 table;
		u16 start, count;
	} __attribute__((packed, aligned(2))) se = { (u32)ct, 0, 255 };
	volatile u8 *z = cp;
	int i, r, g, b, y, x;

	if (scr_depth != 8 || !scr_ref)
		return;
	for (i = 0; i < 256; i++) {
		pal8(i, &r, &g, &b);
		ct[i][0] = i;
		ct[i][1] = r * 257, ct[i][2] = g * 257, ct[i][3] = b * 257;
	}
	for (i = 0; i < 50; i++)
		z[i] = 0;
	*(u16 *)(cp + 24) = scr_ref;			/* ioCRefNum */
	screen_gamma();
	*(u16 *)(cp + 26) = 3;				/* cscSetEntries */
	*(u32 *)(cp + 28) = (u32)&se;
	rom_pb(0xA004, cp, 0);
	/* (the loading screen kept as it looks: drawn in the ROM's colors, 0
	 * white and all ones black -- ours the other way round, 255 white, 0
	 * black: each byte inverted. The kernel goes on drawing on it, macfb's
	 * nug_boot_status) */
	for (y = 0; y < scr_h; y++) {		/* (volatile: no loop made a library call) */
		volatile u8 *row = scr + y * scr_row;

		for (x = 0; x < scr_w; x++)
			row[x] ^= 0xff;
	}
}

/* ---- the PowerPC card (ppc/NOTES.md: step 2, the card test) ----
 *
 * On the Color Classic's Processor Upgrade Card the ROM is a Power Mac's:
 * the boot blocks and this run in its 68k emulator (no MMU, no movec --
 * main's first steps would fault), and the 601 is the CPU (Gestalt 'sysa'
 * 2). For now: what the 68k side sees shown, the native test (ppc_blob)
 * copied to CT_ADDR and run by the nanokernel's back door (start.S's
 * enter_ppc); it shows the 601's own and stops. Restart to leave. */
#include "ct.h"
extern u8 ppc_blob[], ppc_blob_end[];
void enter_ppc(u32 pc, u32 r3);

static struct ct_info cti;

static void puthex(u32 v)
{
	int i;

	for (i = 28; i >= 0; i -= 4)
		putch("0123456789ABCDEF"[(v >> i) & 15]);
}

/* PRAM (the ROM's _ReadXPRam, _WriteXPRam): one byte at a */
static u8 xpram_rd(u32 a)
{
	u8 b = 0;
	register u32 d0 __asm__("d0") = (1 << 16) | a;
	register u8 *a0 __asm__("a0") = &b;

	ints_on();
	__asm__ volatile(".short 0xA051" : "+d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	ints_off();
	return b;
}

static void xpram_wr(u32 a, u8 v)
{
	u8 b = v;
	register u32 d0 __asm__("d0") = (1 << 16) | a;
	register u8 *a0 __asm__("a0") = &b;

	ints_on();
	__asm__ volatile(".short 0xA052" : "+d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	ints_off();
}

static void ppc_card(void)
{
	static const u32 sel[] = { 0x6D616368, 0x70726F63, 0x63707574, 0x70636C6B,	/* mach proc cput pclk */
				   0x62636C6B, 0x72616D20, 0x726F6D20, 0x726F6D76 };	/* bclk ram  rom  romv */
	u32 rom = LM32(0x2AE), heap = LM32(LM32(0x2A6)), n = ppc_blob_end - ppc_blob, i;
	int e, y, x, nb = scr_w * scr_depth / 8;

	for (y = 0; y < scr_h; y++)
		for (x = 0; x < nb; x++)
			scr[y * scr_row + x] = scr_depth <= 8 ? 0x00 : 0xFF;
	cx = cy = 0;
	puts_("Nugget Linux: a PowerPC. The card test.\n");
	for (i = 0; i < sizeof sel / sizeof sel[0]; i++) {
		u32 v = gestalt(sel[i], &e);

		putch(sel[i] >> 24);
		putch(sel[i] >> 16);
		putch(sel[i] >> 8);
		putch(sel[i]);
		putch(' ');
		if (e)
			puts_("--------");
		else
			puthex(v);
		puts_(i % 3 == 2 ? "\n" : "  ");
	}
	puts_("\nROM ");
	puthex(rom);
	putch(' ');
	puthex(LM32(rom));
	putch(' ');
	puthex(LM32(rom + 8));
	puts_(" CPUFlag ");
	putdec(LM8(0x12F));
	puts_("\nMemTop ");
	puthex(LM32(0x108));
	puts_(" heap end ");
	puthex(heap);
	puts_(" here ");
	puthex((u32)s2_hdr);
	puts_("\nScreen ");
	puthex((u32)scr);
	puts_(" row ");
	putdec(scr_row);
	puts_(" ");
	putdec(scr_w);
	putch('x');
	putdec(scr_h);
	putch('x');
	putdec(scr_depth);
	putch('\n');
	if (heap + 0x10000 > CT_ADDR || (u32)s2_hdr < CT_ADDR + 0x10000)
		halt("no room for the test at CT_ADDR.");
	for (i = 0; i < n; i++)
		((u8 *)CT_ADDR)[i] = ppc_blob[i];
	cti.scr = (u32)scr;
	cti.row = scr_row;
	cti.depth = scr_depth;
	cti.w = scr_w;
	cti.h = scr_h;
	cti.font = (u32)font8x16;
	cti.rombase = rom;
	cti.memtop = LM32(0x108);
	{	/* (PRAM $B0's bit 0: the card's ROM hands over to the 68040 or
		 * keeps the 601 by it at power-on -- cpuswitch set it to come
		 * here; put back, so the next power-on is the 68040's again) */
		u8 b0 = xpram_rd(0xB0);

		xpram_wr(0xB0, b0 ^ 1);
		puts_("PRAM $B0 ");
		puthex(b0);
		puts_(" -> ");
		puthex(xpram_rd(0xB0));
		puts_(": the 68040 at the next power-on.\n");
	}
	puts_("Into the 601, by the back door...\n");
	cti.cy = cy;
	ints_on();
	enter_ppc(CT_ADDR, (u32)&cti);
	ints_off();
	halt("the back door stayed shut.");
}

/*
 * A long read that may find nothing there (an empty NuBus slot): the bus
 * error's vector ours meanwhile, and its frame thrown away -- the stack
 * as it was, on at 1: (Linux's hwreg_present's way). 0: a bus error.
 */
static int probe_l(u32 a, u32 *v)
{
	u32 vbr, *vec, old, ok, got = 0;

	__asm__ volatile("movec %%vbr,%0" : "=r"(vbr));
	vec = (u32 *)(vbr + 8);
	old = *vec;
	__asm__ volatile("lea 1f,%%a0\n\t"
			 "move.l %%a0,(%3)\n\t"
			 "move.l %%sp,%%a1\n\t"
			 "moveq #0,%0\n\t"
			 "nop\n\t"
			 "move.l (%2),%1\n\t"
			 "nop\n\t"
			 "moveq #1,%0\n"
			 "1:\tmove.l %%a1,%%sp"
			 : "=&d"(ok), "+d"(got) : "a"(a), "a"(vec) : "a0", "a1", "memory", "cc");
	*vec = old;
	*v = got;
	return ok;
}

/*
 * The SCC IOP's bypass (the IIfx, the Quadra 900 and 950): their SCC is the
 * IOP's, a 6502's, till it sets bypass ($F030's bit 0, its own register);
 * with the ROM's firmware in there, the SCC reads as 0 at SCCRd -- Linux's
 * serial console (console=ttyS0, before the screen's) waited its 5 ms for
 * each character, never ready: minutes at "STARTING LINUX". So the IOP
 * held in reset, our six bytes loaded in its RAM (sei; bypass on; loop),
 * their reset, IRQ and NMI vectors at $7FFA-F (its $FFFA-F too: the top
 * 2 KB mirrored), and let go. Linux leaves the SCC IOP alone (iop.c).
 * Returns the IOP's status register after: bit 0, in bypass.
 */
static u8 iop_scc_bypass(u32 base)
{
	volatile u8 *iop = (volatile u8 *)base;
	const char *code = "\x78\xA9\x01\x8D\x30\xF0\x4C\x06\x7F";	/* $7F00: sei; lda #1; sta $F030; jmp * */
	int i;

	iop[4] = 0x32;			/* (status: autoincrement, reset held, its host interrupts cleared) */
	iop[0] = 0x7F;			/* (the RAM's address: $7F00) */
	iop[2] = 0x00;
	for (i = 0; i < 9; i++)
		iop[8] = code[i];
	iop[0] = 0x7F;			/* (the vectors: NMI, reset, IRQ) */
	iop[2] = 0xFA;
	iop[8] = 0x06; iop[8] = 0x7F;
	iop[8] = 0x00; iop[8] = 0x7F;
	iop[8] = 0x06; iop[8] = 0x7F;
	iop[4] = 0x36;			/* (running) */
	for (i = 0; i < 100000; i++)	/* (a few ms: plenty, for six instructions) */
		__asm__ volatile("nop");
	return iop[4];
}

/*
 * The ROM (ROMBase, as the 68k sees it: 4 MB of it -- the PowerPC card's
 * whole 4 MB, the nanokernel in it; another Mac's own mirrored in it), then
 * the top 256 KB of each NuBus slot's space, 9 to E (its card's declaration
 * ROM, on whichever byte lanes it uses: 32 KB on one lane takes 128 KB; an
 * empty slot's all zero), copied
 * to the disk's room for them, ROMDUMP=1 make-mac030.sh's, a 16 KB piece
 * at a time through buf (the driver's reads and writes are RAM's) --
 * ppc/romdump.py takes them out. Never committed.
 */
static void rom_dump(u8 *buf, int text)
{
	u32 rb = LM32(0x2AE), dn = hdr32(S2_DUMPSIZE), d, src;
	int i, s24 = !(LM8(0xCB2) & 1);		/* (MMU32Bit: the addressing now) */

	if (!hdr32(S2_DUMPOFF) || !dn)
		return;
	if (text)
		puts_("The ROM at "), puthex(rb), puts_(" to the disk");
	else
		plus_text(MSG_Y, "COPYING THE ROM");
	for (d = 0; d < dn; d += 0x4000) {
		int err;

		if (d < 0x400000)
			for (i = 0; i < 0x4000 / 4; i++)
				((u32 *)buf)[i] = ((volatile u32 *)(rb + d))[i];
		else {		/* (slot 9 + n: in 24-bit mode its 1 MB at $s00000,
				 * the card's ROM mirrored at its top) */
			u32 n = (d - 0x400000) >> 18, sl = 9 + n;

			src = (s24 ? sl << 20 | 0xC0000 : 0xF0000000 | sl << 24 | 0xFC0000) + (d & 0x3FFFF);
			for (i = 0; i < 0x4000 / 4; i++)
				if (!probe_l(src + 4 * i, &((u32 *)buf)[i]))
					((u32 *)buf)[i] = 0;
		}
		err = rom_write(hdr32(S2_OFF) + hdr32(S2_DUMPOFF) + d, buf, 0x4000);
		if (err) {
			if (text)
				puts_(" write error "), putdec((u32)-err);
			break;
		}
		if (text && !(d & 0x3FFFF))
			putch('.');
	}
	if (text) {
		puts_(" first ");
		puthex(((volatile u32 *)rb)[0]);
		putch('\n');
	} else
		plus_text(MSG_Y, "LOADING");
}

/* ---- the PowerPC card's Linux (ppc/NOTES.md: step 3) ----
 *
 * The payload's PowerPC kernel (mkdisk.py --ppc: a raw vmlinux) read to
 * PB_KADDR, PRAM put back for the 68040 as the card test does, ppc/boot601
 * copied to PB_ADDR and entered by the back door with a struct pb_info
 * (pb.h): it turns the 575's interrupts off, makes the device tree and
 * goes into the kernel. No PowerPC kernel on the disk: the card test. */
#include "pb.h"
extern u8 pb_blob[], pb_blob_end[];

static struct pb_info pbi;

static void ppc_boot(void)
{
	u32 heap = LM32(LM32(0x2A6)), koff = hdr32(S2_PKOFF), ksize = hdr32(S2_PKSIZE);
	u32 n = pb_blob_end - pb_blob, got, chunk, i, ram, kaddr;
	int e, y, x, nb = scr_w * scr_depth / 8;
	const char *cl = "console=tty0";

	if (!koff || !ksize) {
		ppc_card();
		return;
	}
	/* (our palette, 0 black and 255 white, set now: offb can't set the
	 * colors and fbcon draws index 7 on 0 -- in the ROM's palette tan on
	 * white. The screen cleared to 0 after: stage 2's and boot601's text,
	 * ink all ones, white on black as the console's) */
	screen_pal8();
	for (y = 0; y < scr_h; y++)
		for (x = 0; x < nb; x++)
			scr[y * scr_row + x] = scr_depth <= 8 ? 0x00 : 0xFF;
	cx = cy = 0;
	puts_("Nugget Linux: the PowerPC Upgrade Card.\n");
	{	/* (PRAM $B0's bit 0 cleared first thing: the 68040 again at the
		 * next power-on, whatever stops this start -- one that gets to
		 * the PowerPC's /etc/rc sets it again, cpuswitch keep. Cleared,
		 * not flipped: a start here is the 601's however the bit read) */
		u8 b0 = xpram_rd(0xB0);

		if (b0 & 1)
			xpram_wr(0xB0, b0 & ~1);
	}
	{	/* the kernel read above the ROM's stack, past the device tree
		 * (PB_FDT), below BufPtr: read between the system heap and
		 * stage 2 (as the 68k kernel's first part is), the card's
		 * back door never opened -- something of the card ROM's lives
		 * there */
		u32 sp, top = LM32(0x10C);

		__asm__ volatile("move.l %%sp,%0" : "=r"(sp));
		kaddr = (sp + 0x40000 + 0xFFFFF) & ~0xFFFFF;
		if (kaddr < PB_FDT + 0x100000)
			kaddr = PB_FDT + 0x100000;
		if (heap + 0x10000 > PB_ADDR || kaddr + ksize + 0x10000 > top)
			halt("no room for the PowerPC kernel.");
	}
	rom_dump((u8 *)kaddr, 1);
	puts_("Reading the kernel");
	for (got = 0; got < ksize; got += chunk) {
		int err;

		chunk = ksize - got < 0x4000 ? ksize - got : 0x4000;
		err = rom_read(hdr32(S2_OFF) + koff + got, (u8 *)kaddr + got, (chunk + 511) & ~511);
		if (err) {
			puts_(" read error ");
			putdec((u32)-err);
			puts_(" at ");
			puthex(hdr32(S2_OFF) + koff + got);
			halt(", can't read the kernel.");
		}
		if (!(got & 0x3FFFF))
			putch('.');
	}
	putch(' ');
	putdec(ksize >> 10);
	puts_(" KB\n");
	for (i = 0; i < n; i++)
		((u8 *)PB_ADDR)[i] = pb_blob[i];
	ram = gestalt(0x72616D20, &e);		/* 'ram ' */
	pbi.magic = PB_MAGIC;
	pbi.flags = PB_CARD;
	pbi.kaddr = kaddr;
	pbi.ksize = ksize;
	pbi.memsize = e ? LM32(0x108) : ram;
	pbi.scr = (u32)scr;
	pbi.row = scr_row;
	pbi.depth = scr_depth;
	pbi.w = scr_w;
	pbi.h = scr_h;
	pbi.fdt = PB_FDT;
	pbi.cpu_hz = 66000000;
	pbi.bus_hz = 33000000;
	for (i = 0; cl[i] && i < sizeof(pbi.cmdline) - 1; i++)
		pbi.cmdline[i] = cl[i];
	{	/* (nugget.rom=: the card's own ROM, at physical 0x40000000 to
		 * the 601 (the 575's hidden) -- its FONT 12 the same Chicago,
		 * for the desktop) */
		const char *t = " nugget.rom=40000000";
		u32 k;

		for (k = 0; t[k] && i < sizeof(pbi.cmdline) - 1; k++)
			pbi.cmdline[i++] = t[k];
	}
	disp_color = scr_depth == 8;	/* (the Display page's: always 256 colors here) */
	i = disp_args((char *)pbi.cmdline, i, sizeof(pbi.cmdline));
	pbi.font = (u32)font8x16;
	pbi.scc = LM32(0x1DC);
	puts_("RAM ");
	putdec(pbi.memsize >> 20);
	puts_(" MB. Into the 601, then Linux...\n");
	{	/* (the back door, up to three times: 68k interrupts masked the
		 * first two -- one landing between RESET and $FE03 may be what
		 * kept it shut on some boots -- then on, as the card test) */
		int t;

		for (t = 1; t <= 3; t++) {
			if (t > 1) {	/* (shown only if it took more than one) */
				puts_("The back door, try ");
				putdec(t);
				puts_(t < 3 ? ", interrupts masked\n" : ", interrupts on\n");
			}
			pbi.cy = cy;
			if (t == 3)
				ints_on();
			enter_ppc(PB_ADDR, (u32)&pbi);
			ints_off();
		}
	}
	halt("the back door stayed shut.");
}

/* ---- the bootinfo (asm/bootinfo.h, bootinfo-mac.h) ---- */

static u8 bi[1024] __attribute__((aligned(4)));
static u32 bi_len;

static void bi_rec(u16 tag, const void *data, u32 n)
{
	u32 size = (4 + n + 3) & ~3;
	u8 *p = bi + bi_len;
	u32 i;

	*(u16 *)p = tag;
	*(u16 *)(p + 2) = size;
	for (i = 0; i < size - 4; i++)
		p[4 + i] = i < n ? ((const u8 *)data)[i] : 0;
	bi_len += size;
}

static void bi_u32(u16 tag, u32 v)
{
	bi_rec(tag, &v, 4);
}

#ifdef VERBOSE
/* (a label and a value in n hex digits on line l at j: the new end) */
static int vb_add(char *l, int j, const char *t, u32 v, int n)
{
	while (*t)
		l[j++] = *t++;
	while (n--)
		l[j++] = "0123456789ABCDEF"[(v >> (4 * n)) & 15];
	l[j] = 0;
	return j;
}
#endif

void main(void)
{
	u32 mach, proc, fpu = 0, memtop = LM32(0x108), koff = hdr32(S2_KOFF), ksize = hdr32(S2_KSIZE);
	u32 kend = hdr32(S2_KEND), kstext = hdr32(S2_KSTEXT), got, chunk, mem[2];
	u32 k1, k1_end, k2, k2_end, s2_base = (u32)s2_hdr;
	int err, e2;
	u8 iop_st = 0;
	/* (the modem port too; the root the disk's fourth partition, ext2 --
	 * rootwait: the SCSI bus scanned after the kernel would look; quiet,
	 * and loglevel=1: no message but an emergency on the screen -- the
	 * first word there ends the loading screen, the console seen till the
	 * desktop's up. dmesg has them all) */
	const char *cl = "console=ttyS0,9600 console=tty0 root=/dev/sda4 rootwait rw scsi_mod.max_luns=1"
#ifndef VERBOSE		/* (VERBOSE=1 make-mac030.sh: the messages shown) */
		" quiet loglevel=1"
#endif
		;
#ifdef NOFPU	/* (MAME's test build: its 5380's pseudo-DMA crashed mac_scsi --
		 * a jump to 0 in macscsi_pread; the real SE/30's is fine) */
	const char *cl0 = " mac_scsi.setup_use_pdma=0 mac_esp.nopdma=1"	/* (and the LC 575's ESP: MAME's PDMA register takes no byte reads) */
#ifdef VERBOSE
		" log_buf_len=128k nugsound.beep=1"
#endif
		;
#elif defined(VERBOSE)	/* (the whole start kept for dmesg: the ESP's dumps
			 * filled the 16 KB default) */
	const char *cl0 = " log_buf_len=128k nugsound.beep=1";
#else
	const char *cl0 = " log_buf_len=128k";	/* (the start kept for dmesg: the ESP's dumps on the LC 575 filled the 16 KB default) */
#endif
	const char *cl1 = " fbcon=margin:1";	/* (1 bit: its margins black -- 0, the
						 * default, is white on MONO01: a white
						 * strip under the SE/30's 21 rows) */

	disp_want();			/* (the Display settings, while they're there) */
	screen_find();
	ints_off();
	if (has_gestalt()) {		/* (a PowerPC: the card test) */
		int e;

#ifdef CT_FORCE	/* (a test: the 68k half of it on a 68k Mac, the door shut there) */
		if (1)
#else
		if (gestalt(0x73797361, &e) == 2 && !e)	/* 'sysa' */
#endif
			ppc_boot();
	}
	ints_on();
	c040 = LM8(0x12F) >= 4;			/* CPUFlag: 4 the 68040 */
	ints_off();
	if (c040)
		__asm__ volatile(".chip 68040\n\tcpusha %%dc\n\tmovec %%tc,%0\n\t"
				 "movec %%dtt0,%1\n\t.chip 68030" : "=d"(tc40), "=d"(dtt40));
	else {
		tc = read_tc();
		__asm__ volatile("pmove %%crp,%0" : "=m"(crp));
		__asm__ volatile("pmove %%tt0,%0" : "=m"(tt[0]));
		__asm__ volatile("pmove %%tt1,%0" : "=m"(tt[1]));
	}
	if (has_gestalt()) {	/* (the DAFB Macs, and the IIfx's NuBus card: their
				 * screen at 8 bits; any screen at 8 already: its
				 * driver found, for our colors -- screen_pal8) */
		int e;
		u32 m = gestalt(0x6D616368, &e);	/* 'mach' */

		if (!e && ((c040 && (m == 89 || m == 90 || m == 92 || m == 94 || m == 95)) ||
			   m == 13 || scr_depth == 8)) {
			disp_color = 1;
			if (disp_want() & DP_MONO) {	/* (Display's Black & White) */
				disp_did |= DP_ASKED;
				screen_mode(1);
				mono_err = depth_err;
				if (scr_depth == 1)
					disp_did |= DP_MONO;
			}
			if (scr_depth != 1)
				screen_mode(8);	/* (the color desktop's) */
			screen_gamma();
		}
	}
	{		/* (the screen white: the ROM's gray and its happy Mac gone) */
		int y, x, nb = scr_w * scr_depth / 8;
		u8 k = scr_depth <= 8 ? 0x00 : 0xFF;

		for (y = 0; y < scr_h; y++)
			for (x = 0; x < nb; x++)
				scr[y * scr_row + x] = k;
	}
	plus_screen();
	if (has_gestalt()) {
		int e3;

		mach = gestalt(0x6D616368, &err);	/* 'mach' */
		proc = gestalt(0x70726F63, &e2);	/* 'proc' */
		fpu = gestalt(0x66707520, &e3);		/* 'fpu ': 1 68881, 2 68882 */
		if (c040)		/* (3: the 68040's own -- FPU_68040) */
			fpu = !e3 && fpu == 3 ? 4 : 0;
		else if (e3 || fpu > 2)
			fpu = 0;
	} else {		/* (BoxFlag + 6: the old ones' Gestalt; CPUFlag + 1) */
		mach = LM8(0xCB1) + 6;
		proc = LM8(0x12F) + 1;
		err = e2 = 0;
		/* (the II, IIx, IIcx and SE/30's ROM, 97221136: in MAME's SE/30
		 * BoxFlag + 6 made it 10, the Portable -- the SE/30 the one of
		 * them with its own screen, at 0xFE000000 on) */
	}
	/* (the SE/30: its own 512 x 342 screen, rows of 64 bytes -- with the
	 * II family's ROM (97221136) and no Gestalt, the stock one; with a
	 * ROM that says a IIci or IIsi (11, 18), BMOW's, made from those for
	 * it. And it has a 68882. The Classic II, the other 030 with such a
	 * screen, has Gestalt and says so.) */
	if (LM16(0x106) == 64 &&
	    (err ? 0 : mach) != 17 &&
	    ((!has_gestalt() && LM32(LM32(0x2AE)) == 0x97221136) || mach == 11 || mach == 18)) {
		mach = 9;
		err = 0;
#ifdef NOFPU	/* (MAME's SE/30: its 68882 breaks Linux's FPU state -- every
		 * program failed, /dev never made; the real SE/30's is fine) */
		fpu = 0;
#else
		fpu = 2;
#endif
	}
	{			/* (where the ROM's stack is: kept clear) */
		u32 sp;

		__asm__ volatile("move.l %%sp,%0" : "=r"(sp));
		/* from past the system heap to stage 2 (under the ROM's
		 * stack), and from above the stack to KSTAGE2_END (if that's
		 * above it: 8 MB's; with more, the first's room enough) */
		k1 = (LM32(LM32(0x2A6)) + 0x10000 + 0xFFFF) & ~0xFFFF;
		if (k1 < KSTAGE1)
			k1 = KSTAGE1;
		k1_end = s2_base & ~0xFFFF;
		k2 = (sp + STACK_CLEAR + 0xFFFF) & ~0xFFFF;
		k2_end = KSTAGE2_END > k2 ? KSTAGE2_END : k2;
		if (k1_end <= k1)
			halt("no room between the system heap and the ROM's stack.");
	}
	if (!ksize || ksize > (k1_end - k1) + (k2_end - k2))
		halt("the kernel doesn't fit where it's read to.");
	if (kstext != KERNEL_ADDR || kend + sizeof(bi) > s2_base)
		halt("the kernel doesn't fit where it runs.");

	rom_dump((u8 *)k1, 0);		/* (ROMDUMP=1's: through where the kernel goes) */
	/* the kernel, 64 KB at a time, a bar as it comes: its first part
	 * below the ROM's stack, the rest above */
	for (got = 0; got < ksize; got += chunk) {
		u32 at = got < k1_end - k1 ? k1 + got : k2 + got - (k1_end - k1);
		u32 room = got < k1_end - k1 ? k1_end - k1 - got : 0x4000;

		chunk = ksize - got < 0x4000 ? ksize - got : 0x4000;	/* (16 KB: a 64 KB read failed on the Mac TV) */
		if (chunk > room)
			chunk = room;
		/* (whole blocks: the driver reads no less -- the last one's
		 * padding read too, harmlessly, past the kernel) */
		err = rom_read(hdr32(S2_OFF) + koff + got, (u8 *)at, (chunk + 511) & ~511);
		if (err) {
			puts_("read error ");
			putdec((u32)-err);
			halt("can't read the kernel.");
		}
		plus_bar(got + chunk, ksize, 0x55);
	}
	plus_text(MSG_Y, "STARTING LINUX");
	/* (the ROM's done with: the SCC IOP's Macs' SCC put in bypass, for
	 * Linux's serial ports; not in it, no console on the modem port) */
	if (mach == 13 || mach == 20 || mach == 26) {
		iop_st = iop_scc_bypass(mach == 13 ? 0x50F04000 : 0x50F0C000);
		if (!(iop_st & 1))
			cl += 19;		/* ("console=ttyS0,9600 ") */
	}
#ifdef VERBOSE
	{	/* (what Linux is told of the screen, and the machine: under it,
		 * held a few seconds for a photo) */
		static char l1[64], l2[64];
		int j;

		j = 0;
		j = vb_add(l1, j, "SCR ", (u32)scr, 8);
		j = vb_add(l1, j, " PHYS ", phys_of((u32)scr), 8);
		j = vb_add(l1, j, " ROW ", scr_row, 4);
		j = vb_add(l1, j, " MACH ", mach, 4);
		j = 0;
		j = vb_add(l2, j, "DEPTH ", scr_depth, 4);
		j = vb_add(l2, j, " W ", scr_w, 4);
		j = vb_add(l2, j, " H ", scr_h, 4);
		j = vb_add(l2, j, " MMU32 ", LM8(0xCB2), 2);
		j = vb_add(l2, j, " IOP ", iop_st, 2);
		plus_text(MSG_Y + 16, l1);
		plus_text(MSG_Y + 32, l2);
		for (j = 0; j < 40000000; j++)	/* (some seconds) */
			__asm__ volatile("nop");
	}
#endif
	plus_bar_empty();
	plus_bar(1, 8, 0xff);

	/* the bootinfo */
	bi_u32(1, 3);				/* BI_MACHTYPE: MACH_MAC */
	bi_u32(2, c040 ? 4 : 2);		/* BI_CPUTYPE: CPU_68030 2, CPU_68040 4 */
	bi_u32(3, fpu);				/* BI_FPUTYPE: FPU_68881 1, 68882 2 */
	bi_u32(4, c040 ? 4 : 2);		/* BI_MMUTYPE: MMU_68030 2, MMU_68040 4 */
	/* the memory as it is with the MMU off: each run of pages that are
	 * physically one after another, from logical 0 to MemTop (the 030
	 * Macs' banks: one run each) */
	{
		u32 la, pa, start = 0, base = phys_of(0), len = 0, top = memtop, seen[8][2];
		int n = 0, i;

		/* (24-bit mode, IS 8: the logical space 16 MB, then round again --
		 * MemTop 32 MB in MAME made the same 8 MB twice) */
		if (!c040 && (tc & 0x80000000) && ((tc >> 16) & 15) && top > (1u << (32 - ((tc >> 16) & 15))))
			top = 1u << (32 - ((tc >> 16) & 15));
		for (la = 0; la <= top && n < 8; la += 0x8000) {
			pa = la < top ? phys_of(la) : 0xFFFFFFFF;
			if (pa >= 0x40000000)	/* (RAM's below: in 24-bit mode the
						 * logical 8 MB on are the ROM, I/O) */
				pa = 0xFFFFFFFF;
			if (pa != 0xFFFFFFFF && len && pa == base + len) {
				len += 0x8000;
				continue;
			}
			for (i = 0; i < n && len; i++)	/* (one already had) */
				if (base < seen[i][0] + seen[i][1] && base + len > seen[i][0])
					len = 0;
			if (len) {
				seen[n][0] = base;
				seen[n][1] = len;
				n++;
			}
			base = pa;		/* (a run starts here, or none: not RAM) */
			len = pa != 0xFFFFFFFF ? 0x8000 : 0;
			(void)start;
		}
		/* (more RAM than the ROM maps -- BMOW's in 24-bit mode, 8 MB of
		 * 128: its first run, from 0, made longer by what's there past
		 * it, a megabyte at a time, up to MemTop: each found by a
		 * pattern written and read back that isn't seen at the bottom
		 * too, then put back) */
		/* (the 68040 Macs too, past MemTop, up to 256 MB: in 24-bit
		 * mode MemTop is 8 MB however much is in there -- the Color
		 * Classic's desktop crawled, its memory gone. Its copyback
		 * cache pushed first: a dirty line of the kernel just read,
		 * pushed mid-probe, would be put back stale) */
		if (c040)
			__asm__ volatile(".chip 68040\n\tcpusha %%dc\n\t.chip 68030" ::: "memory");
		if (n == 1 && seen[0][0] == 0 && (c040 || memtop > seen[0][1])) {
			u32 got_ = ram_run(0, c040 ? 0x10000000 : memtop);	/* (from 0: the
							 * tags check the mapped part too) */

			if (got_ > seen[0][1])
				seen[0][1] = got_;
			/* (the SE/30's second bank at 64 MB, when the first
			 * ends before all of it) */
			if (mach == 9 && seen[0][1] < memtop && seen[0][1] <= 0x04000000) {
				u32 b = ram_run(0x04000000, 0x04000000 + memtop - seen[0][1]);

				if (b) {
					seen[1][0] = 0x04000000;
					seen[1][1] = b;
					n = 2;
				}
			}
		}
		for (i = 0; i < n; i++) {
			mem[0] = seen[i][0];
			mem[1] = seen[i][1];
			bi_rec(5, mem, 8);	/* BI_MEMCHUNK */
		}
	}
	{
		static char line[256];
		u32 n = 0, k;

		while (cl[n] && n < sizeof(line) - 1)
			line[n] = cl[n], n++;
		for (k = 0; cl0[k] && n < sizeof(line) - 1; k++)
			line[n++] = cl0[k];
		if (scr_depth == 1)
			for (k = 0; cl1[k] && n < sizeof(line) - 1; k++)
				line[n++] = cl1[k];
		{		/* (nugget.rom=: the ROM's physical address, for
				 * the desktop's Chicago, through /dev/mem) */
			const char *t = " nugget.rom=";
			u32 rb = phys_of(LM32(0x2AE));
			int sh;

			for (k = 0; t[k] && n < sizeof(line) - 1; k++)
				line[n++] = t[k];
			for (sh = 28; sh >= 0 && n < sizeof(line) - 1; sh -= 4)
				line[n++] = "0123456789abcdef"[(rb >> sh) & 15];
		}
		{		/* (nugget.setdepth=: SetDepth's answer, in hex --
				 * 0 done, else the step that failed: every build, for
				 * the Display page's settings on a real machine) */
			const char *t = " nugget.setdepth=";
			int sh;

			for (k = 0; t[k] && n < sizeof(line) - 1; k++)
				line[n++] = t[k];
			for (sh = 12; sh >= 0 && n < sizeof(line) - 1; sh -= 4)
				line[n++] = "0123456789abcdef"[(((mono_err & 0xFF) << 8 | (depth_err & 0xFF)) >> sh) & 15];
		}
#ifdef VERBOSE
		if (depth_vp) {	/* (its first 40 bytes) */
			const char *t = " nugget.vp=";
			int sh, j;

			for (k = 0; t[k] && n < sizeof(line) - 1; k++)
				line[n++] = t[k];
			for (j = 0; j < 40; j += 2)
				for (sh = 12; sh >= 0 && n < sizeof(line) - 1; sh -= 4)
					line[n++] = "0123456789abcdef"[(LM16(depth_vp + j) >> sh) & 15];
		}
#endif
		n = disp_args(line, n, sizeof(line));
		bi_rec(7, line, n + 1);		/* BI_COMMAND_LINE */
	}
	bi_u32(0x8000, err ? 88 : mach);	/* BI_MAC_MODEL */
	bi_u32(0x8001, phys_of((u32)scr));	/* BI_MAC_VADDR: as the MMU off has it */
	bi_u32(0x8002, scr_depth);
	bi_u32(0x8003, scr_row);
	bi_u32(0x8004, (u32)scr_h << 16 | scr_w);
	bi_u32(0x8005, (u32)scr);		/* BI_MAC_VLOGICAL */
	bi_u32(0x8006, LM32(0x1D8));		/* BI_MAC_SCCBASE: SCCRd */
	bi_u32(0x8007, LM32(0x20C));		/* BI_MAC_BTIME: Time */
	bi_u32(0x8008, 0);			/* BI_MAC_GMTBIAS */
	bi_u32(0x8009, memtop >> 20);		/* BI_MAC_MEMSIZE: MB */
	bi_u32(0x800A, e2 ? 3 : proc);		/* BI_MAC_CPUID */
	bi_u32(0x800B, LM32(0x2AE));		/* BI_MAC_ROMBASE */
	*(u16 *)(bi + bi_len) = 0;		/* BI_LAST */
	bi_len += 4;

	{
		u32 n1 = ksize < k1_end - k1 ? ksize : k1_end - k1;
		static u32 g[8];

		g[0] = k1;
		g[1] = n1;
		g[2] = k2;
		g[3] = ksize - n1;
		g[4] = kend;
		g[5] = (u32)bi;
		g[6] = bi_len;
		g[7] = kstext;
		/* (the kernel's place, its bootinfo, and this, the same with the MMU
	 * off: it's copied with it on, then it's turned off here) */
	{
		extern u8 _end[];

		if (!identity(KERNEL_ADDR, kend + sizeof(bi)) ||
		    !identity(k1, k1_end) || !identity(k2, k2_end) ||
		    !identity(s2_base, (u32)_end))
			halt("the ROM's MMU moves where the kernel goes.");
	}
	/* (the MEMCjr Macs -- the LC/Performa 475 and 575, the Quadra 605:
	 * their DAFB's blank interrupt, the ROM's, off and cleared: on slot
	 * F's line, held till it's cleared at the chip, with no driver of
	 * Linux's for it -- its slot dispatch looped there for good. macfb
	 * takes it on.) */
	screen_pal8();
	if (c040 && (mach == 89 || mach == 90 || mach == 92 || mach == 94 || mach == 95)) {
		phys_write(0xF9800104, 0);	/* (Swatch: interrupts enabled, none) */
		phys_write(0xF9800114, 0);	/* (the blank's cleared) */
	}
	if (c040)
		go_linux40(g);
	else
		go_linux(g);
	}
}
