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

/* stage 2's progress blocks, after bb.S's */
static void mark(int n)
{
	int narrow = LM16(0x106) <= 128, r, i;	/* (as bb.S's markr) */
	u8 *p = (u8 *)LM32(0x824) + n * (narrow ? 4 : 16);

	for (r = 0; r < 8; r++, p += LM16(0x106))
		for (i = 0; i < (narrow ? 3 : 12); i++)
			p[i] = 0xFF;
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

static void puthex(u32 v, int n)
{
	while (n--)
		putch("0123456789ABCDEF"[(v >> (4 * n)) & 15]);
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

/* a bar under the text, w of it filled (0-256) */
static void bar(int line, int w)
{
	int x, y, y0 = TY0 + line * CH + 4;

	for (y = y0; y < y0 + 8; y++)
		for (x = 0; x < 258; x++)
			pset(TX0 + x, y, y == y0 || y == y0 + 7 || x == 0 || x == 257 || x <= w);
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
 * A long at physical pa, through a transparent translation window (TT0,
 * its 16 MB, all function codes, cache inhibited) for the one read: the
 * ROM's tables are physical addresses, and with BMOW's ROM and 128 MB
 * they weren't where those are with the MMU on (a bus error). Interrupts
 * are off (ints_off) while stage 2 works: nothing else runs meanwhile.
 */
static u32 phys_read(u32 pa)
{
	u32 v, win = (pa & 0xFF000000) | 0x8507, old = tt[0];

	__asm__ volatile("pmove %2,%%tt0\n\tmove.l (%1),%0\n\tpmove %3,%%tt0"
			 : "=&d"(v) : "a"(pa), "m"(win), "m"(old) : "memory");
	return v;
}

static void phys_write(u32 pa, u32 v)
{
	u32 win = (pa & 0xFF000000) | 0x8507, old = tt[0];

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

void main(void)
{
	u32 mach, proc, fpu = 0, memtop = LM32(0x108), koff = hdr32(S2_KOFF), ksize = hdr32(S2_KSIZE);
	u32 kend = hdr32(S2_KEND), kstext = hdr32(S2_KSTEXT), got, chunk, mem[2];
	u32 k1, k1_end, k2, k2_end, s2_base = (u32)s2_hdr;
	int err, e2;
	/* (the modem port too; the root the disk's fourth partition, ext2 --
	 * rootwait: the SCSI bus scanned after the kernel would look) */
	const char *cl = "console=ttyS0,9600 console=tty0 root=/dev/sda4 rootwait rw scsi_mod.max_luns=1";
#ifdef NOFPU	/* (MAME's test build: its 5380's pseudo-DMA crashed mac_scsi --
		 * a jump to 0 in macscsi_pread; the real SE/30's is fine) */
	const char *cl0 = " mac_scsi.setup_use_pdma=0";
#else
	const char *cl0 = "";
#endif
	const char *cl1 = " fbcon=margin:1";	/* (1 bit: its margins black -- 0, the
						 * default, is white on MONO01: a white
						 * strip under the SE/30's 21 rows) */

	screen_find();
	mark(5);			/* (block 5: stage 2's C, the screen found) */
	tc = read_tc();
	__asm__ volatile("pmove %%crp,%0" : "=m"(crp));
	__asm__ volatile("pmove %%tt0,%0" : "=m"(tt[0]));
	__asm__ volatile("pmove %%tt1,%0" : "=m"(tt[1]));
	mark(6);			/* (6: the MMU's registers read) */
	{			/* (2 seconds, interrupts on, nothing drawn: a crash
				 * here is the ROM's, on a timer, not our drawing) */
		u32 t = LM32(0x16A), n = 0;

		while (LM32(0x16A) - t < 120 && ++n < 20000000)
			;
	}
	mark(7);			/* (7: waited) */
	ints_off();
	puts_("Nugget Linux for 68030 Macs -- stage 2\n\n");
	mark(8);			/* (8: text drawn, interrupts off) */
	if (has_gestalt()) {
		int e3;

		mach = gestalt(0x6D616368, &err);	/* 'mach' */
		proc = gestalt(0x70726F63, &e2);	/* 'proc' */
		fpu = gestalt(0x66707520, &e3);		/* 'fpu ': 1 68881, 2 68882 */
		if (e3 || fpu > 2)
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
	mark(9);			/* (9: Gestalt, or not) */
	puts_("machine ");
	putdec(err ? 0 : mach);
	puts_("   processor ");
	putdec(e2 ? 0 : proc);
	puts_("   memory ");
	putdec(memtop >> 10);
	puts_(" KB   ROM ");
	puthex(LM32(0x2AE), 8);
	puts_("\nMMU TC ");
	puthex(read_tc(), 8);
	puts_(" tables ");
	puthex(crp[1], 8);
	puts_(crp[0] & 1 ? "L" : "S");
	puts_(" TT ");
	puthex(tt[0], 8);
	puts_(" ");
	puthex(tt[1], 8);
	puts_("\nscreen ");
	puthex((u32)scr, 8);
	puts_("   ");
	putdec(scr_w);
	puts_(" x ");
	putdec(scr_h);
	puts_(", ");
	putdec(scr_depth);
	puts_(" bits, rows of ");
	putdec(scr_row);
	puts_("\nPixMap ");
	puthex(pm_base, 8);
	puts_(" CACR ");
	puthex(read_cacr(), 8);
	puts_(" VIA ");
	puthex(LM32(0x1D4), 8);
	puts_(" SCC ");
	puthex(LM32(0x1D8), 8);
	puts_("\nheap to ");
	puthex(LM32(LM32(0x2A6)), 8);		/* SysZone's bkLim */
	puts_(" BufPtr ");
	puthex(LM32(0x10C), 8);
	{
		u32 sp;

		__asm__ volatile("move.l %%sp,%0" : "=r"(sp));
		puts_(" SP ");
		puthex(sp, 8);
	}
	mark(10);			/* (10: about to translate) */
	puts_("\nthe screen is at ");
	puthex(phys_of((u32)scr), 8);
	puts_("\nkernel ");
	putdec(ksize >> 10);
	puts_(" KB _stext ");
	puthex(kstext, 8);
	puts_(" _end ");
	puthex(kend, 8);
	puts_("\n");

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
		puts_("read to ");
		puthex(k1, 8);
		puts_("-");
		puthex(k1_end, 8);
		puts_(", ");
		puthex(k2, 8);
		puts_("-\n");
		if (k1_end <= k1)
			halt("no room between the system heap and the ROM's stack.");
	}
	if (!ksize || ksize > (k1_end - k1) + (k2_end - k2))
		halt("the kernel doesn't fit where it's read to.");
	if (kstext != KERNEL_ADDR || kend + sizeof(bi) > s2_base)
		halt("the kernel doesn't fit where it runs.");

	/* the kernel, 64 KB at a time, a bar as it comes: its first part
	 * below the ROM's stack, the rest above */
	mark(11);			/* (11: the kernel's to be read) */
	puts_("\nreading the kernel\n");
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
		bar(cy + 1, (int)((unsigned long long)(got + chunk) * 256 / ksize));
	}
	cy += 2;

	mark(12);			/* (12: read) */
	/* the bootinfo */
	bi_u32(1, 3);				/* BI_MACHTYPE: MACH_MAC */
	bi_u32(2, 2);				/* BI_CPUTYPE: CPU_68030 */
	bi_u32(3, fpu);				/* BI_FPUTYPE: FPU_68881 1, 68882 2 */
	bi_u32(4, 2);				/* BI_MMUTYPE: MMU_68030 */
	/* the memory as it is with the MMU off: each run of pages that are
	 * physically one after another, from logical 0 to MemTop (the 030
	 * Macs' banks: one run each) */
	{
		u32 la, pa, start = 0, base = phys_of(0), len = 0, top = memtop, seen[8][2];
		int n = 0, i;

		/* (24-bit mode, IS 8: the logical space 16 MB, then round again --
		 * MemTop 32 MB in MAME made the same 8 MB twice) */
		if ((tc & 0x80000000) && ((tc >> 16) & 15) && top > (1u << (32 - ((tc >> 16) & 15))))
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
		if (n == 1 && seen[0][0] == 0 && memtop > seen[0][1]) {
			u32 got_ = ram_run(0, memtop);	/* (from 0: the tags check
							 * the mapped part too) */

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
			puts_(i ? ", " : "memory ");
			puthex(mem[0], 8);
			puts_("+");
			putdec(mem[1] >> 10);
			puts_(" KB");
		}
		puts_("\n");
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
		line[n] = 0;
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

	/* (for now, time for a photo: a click, or 15 seconds) */
	puts_("click to start Linux");
	ints_on();
	{
		u32 t = LM32(0x16A);

		while (LM32(0x16A) - t < 900 && (LM8(0x172) & 0x80))	/* MBState */
			;
	}
	ints_off();
	puts_(" -- starting");
	/* (the screen black, all of it: the kernel's console covers only its
	 * rows -- 21 of 16 on the SE/30's 342, the last 6 left white) */
	{
		int y, x, nb = scr_w * scr_depth / 8;
		u8 k = scr_depth <= 8 ? 0xFF : 0x00;

		for (y = 0; y < scr_h; y++)
			for (x = 0; x < nb; x++)
				scr[y * scr_row + x] = k;
	}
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
	go_linux(g);
	}
}
