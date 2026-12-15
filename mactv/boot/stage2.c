/*
 * stage2.c: the Macintosh TV's stage 2 (mactv/boot), run by bb.S with the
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

static void screen_find(void)
{
	u32 gd = LM32(0x8A4);			/* MainDevice: a GDHandle */

	if (gd && LM32(gd)) {
		u32 pmh = LM32(LM32(gd) + 22);	/* gdPMap: a PixMapHandle */
		u32 pm = pmh ? LM32(pmh) : 0;

		if (pm) {
			scr = (u8 *)LM32(pm);
			scr_row = LM16(pm + 4) & 0x3FFF;
			scr_h = (short)LM16(pm + 10) - (short)LM16(pm + 6);
			scr_w = (short)LM16(pm + 12) - (short)LM16(pm + 8);
			scr_depth = LM16(pm + 32);
			return;
		}
	}
	scr = (u8 *)LM32(0x824);		/* ScrnBase, ScreenRow: 1 bit */
	scr_row = LM16(0x106);
	scr_depth = 1;
	scr_w = 640;
	scr_h = 480;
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

static u32 gestalt(u32 sel, int *err)
{
	register u32 d0 __asm__("d0") = sel;
	register u32 a0 __asm__("a0");

	__asm__ volatile(".short 0xA1AD" : "+d"(d0), "=a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	*err = (short)d0;
	return a0;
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
	__asm__ volatile(".short 0xA002" : "=d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory");
	return (short)d0;
}

static u32 read_tc(void)
{
	u32 v;

	__asm__ volatile("pmove %%tc,%0" : "=m"(v));
	return v;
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
	u32 mach, proc, memtop = LM32(0x108), koff = hdr32(S2_KOFF), ksize = hdr32(S2_KSIZE);
	u32 kend = hdr32(S2_KEND), kstext = hdr32(S2_KSTEXT), got, chunk, mem[2];
	u32 k1_end, k2, k2_end;
	int err, e2;
	const char *cl = "";

	screen_find();
	puts_("Nugget Linux for the Macintosh TV -- stage 2\n\n");
	mach = gestalt(0x6D616368, &err);		/* 'mach' */
	proc = gestalt(0x70726F63, &e2);		/* 'proc' */
	puts_("machine ");
	putdec(err ? 0 : mach);
	puts_("   processor ");
	putdec(e2 ? 0 : proc);
	puts_("   memory ");
	putdec(memtop >> 10);
	puts_(" KB   ROM ");
	puthex(LM32(0x2AE), 8);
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
	puts_("   (ScrnBase ");
	puthex(LM32(0x824), 8);
	puts_(")\nMMU TC ");
	puthex(read_tc(), 8);
	puts_("   CACR ");
	puthex(read_cacr(), 8);
	puts_("   VIA ");
	puthex(LM32(0x1D4), 8);
	puts_("   SCC ");
	puthex(LM32(0x1D8), 8);
	puts_("\nsystem heap to ");
	puthex(LM32(LM32(0x2A6)), 8);		/* SysZone's bkLim */
	puts_("   stack ");
	puthex(LM32(0x908), 8);			/* CurStackBase */
	puts_("   BufPtr ");
	puthex(LM32(0x10C), 8);
	{
		u32 sp;

		__asm__ volatile("move.l %%sp,%0" : "=r"(sp));
		puts_("   SP ");
		puthex(sp, 8);
	}
	puts_("\nkernel: ");
	putdec(ksize >> 10);
	puts_(" KB, _stext ");
	puthex(kstext, 8);
	puts_(" _end ");
	puthex(kend, 8);
	puts_("\n");

	{			/* (where the ROM's stack is: kept clear) */
		u32 sp;

		__asm__ volatile("move.l %%sp,%0" : "=r"(sp));
		k1_end = (sp - STACK_CLEAR) & ~0xFFFF;
		if (k1_end > STAGE2_ADDR)
			k1_end = STAGE2_ADDR;
		k2 = (sp + STACK_CLEAR + 0xFFFF) & ~0xFFFF;
		k2_end = KSTAGE2_END;
		if (k1_end <= KSTAGE1 || k2 >= k2_end)
			halt("the ROM's stack isn't where it was expected.");
	}
	if (!ksize || ksize > (k1_end - KSTAGE1) + (k2_end - k2))
		halt("the kernel doesn't fit where it's read to.");
	if (kstext != KERNEL_ADDR || kend + sizeof(bi) > KERNEL_LIMIT)
		halt("the kernel doesn't fit where it runs.");
	if (LM32(LM32(0x2A6)) > KSTAGE1)
		halt("the system heap reaches where the kernel's read to.");

	/* the kernel, 64 KB at a time, a bar as it comes: its first part
	 * below the ROM's stack, the rest above */
	puts_("\nreading the kernel\n");
	for (got = 0; got < ksize; got += chunk) {
		u32 at = got < k1_end - KSTAGE1 ? KSTAGE1 + got : k2 + got - (k1_end - KSTAGE1);
		u32 room = got < k1_end - KSTAGE1 ? k1_end - KSTAGE1 - got : 0x4000;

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

	/* the bootinfo */
	bi_u32(1, 3);				/* BI_MACHTYPE: MACH_MAC */
	bi_u32(2, 2);				/* BI_CPUTYPE: CPU_68030 */
	bi_u32(3, 0);				/* BI_FPUTYPE: none */
	bi_u32(4, 2);				/* BI_MMUTYPE: MMU_68030 */
	mem[0] = 0;
	mem[1] = memtop;
	bi_rec(5, mem, 8);			/* BI_MEMCHUNK */
	bi_rec(7, cl, 1);			/* BI_COMMAND_LINE */
	bi_u32(0x8000, err ? 88 : mach);	/* BI_MAC_MODEL */
	bi_u32(0x8001, (u32)scr);		/* BI_MAC_VADDR (the MMU off: as is) */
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

	puts_("starting Linux");
	{					/* (two seconds: time for a photo) */
		u32 t = LM32(0x16A);

		while (LM32(0x16A) - t < 120)
			;
	}
	{
		u32 n1 = ksize < k1_end - KSTAGE1 ? ksize : k1_end - KSTAGE1;
		static u32 g[8];

		g[0] = KSTAGE1;
		g[1] = n1;
		g[2] = k2;
		g[3] = ksize - n1;
		g[4] = kend;
		g[5] = (u32)bi;
		g[6] = bi_len;
		g[7] = kstext;
		go_linux(g);
	}
}
