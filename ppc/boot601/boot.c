/*
 * boot.c: Nugget Linux's PowerPC boot, the native half (ppc/NOTES.md,
 * step 3). Stage 2 (mac030/boot/stage2.c's ppc_boot), in the card ROM's
 * 68k emulator, has read the kernel to PB_KADDR, copied this to PB_ADDR and
 * come in by the nanokernel's back door (start.S's enter_ppc): native,
 * supervisor, interrupts off, the nanokernel's MMU on (logical = physical
 * for RAM, the screen and I/O), r3 at a struct pb_info (pb.h).
 *
 * Here: the LC 575's interrupts off at their chips (the VIAs, DAFB's
 * blank: Linux has no driver for them yet, and a level held would come
 * back for ever once it turns interrupts on); the device tree made at
 * PB_FDT (the memory, the 601, the screen as the ROM left it, the
 * command line); then the kernel, the MMU off, r3 the tree, r5 0 (no Open
 * Firmware: head_book3s_32.S's device-tree entry).
 *
 * QEMU's harness (qemu/harness.c) runs the same with PB_CARD clear: the
 * MMU already off, no 575.
 */
#include "pb.h"

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define MTSPR(n, v) __asm__ volatile("mtspr %0,%1" : : "i"(n), "r"(v) : "memory")
#define MFSPR(n) ({ u32 v_; __asm__ volatile("mfspr %0,%1" : "=r"(v_) : "i"(n)); v_; })

static struct pb_info in;

static void *mcpy(void *d, const void *s, u32 n)
{
	u8 *dd = d;
	const u8 *ss = s;

	while (n--)
		*dd++ = *ss++;
	return d;
}

static int mcmp(const void *a, const void *b, u32 n)
{
	const u8 *x = a, *y = b;

	for (; n; n--, x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

static u32 slen(const char *s)
{
	u32 n = 0;

	while (s[n])
		n++;
	return n;
}

/* ---- text on the screen, under stage 2's (as the card test's): ink all
 * ones, paper 0, at 8 bits; pushed out of the cache a row at a time ---- */

static int cx, cy;

static void putch(int c)
{
	const u8 *font = (const u8 *)in.font;
	int r, b, x0 = 24 + cx * 8, y0 = 24 + cy * 16;

	if (!font || in.depth != 8)
		return;
	if (c == '\n') {
		cx = 0;
		cy++;
		return;
	}
	if (y0 + 16 > (int)in.h - 48)		/* (above the marks) */
		return;
	for (r = 0; r < 16; r++) {
		u8 g = font[(c & 0xFF) * 16 + r];
		u8 *p = (u8 *)in.scr + (y0 + r) * in.row + x0;

		for (b = 0; b < 8; b++)
			p[b] = g & (0x80 >> b) ? 0xFF : 0;
		__asm__ volatile("dcbst 0,%0\n\tdcbst 0,%1" : : "r"(p), "r"(p + 7) : "memory");
	}
	__asm__ volatile("sync" : : : "memory");
	cx++;
}

static void puts_(const char *s)
{
	while (*s)
		putch(*s++);
}

static void puthex(u32 v)
{
	int i;

	for (i = 28; i >= 0; i -= 4)
		putch("0123456789ABCDEF"[(v >> i) & 15]);
}

/* ---- the exceptions, till the kernel has its own: each vector's stub
 * (vec_stub) comes here, the MMU off, by pb_fault's fresh stack ---- */

void pb_fatal(u32 vec)
{
	puts_("\nException ");
	puthex(vec);
	puts_(" at ");
	puthex(MFSPR(26));		/* SRR0 */
	puts_(" MSR ");
	puthex(MFSPR(27));		/* SRR1 */
	puts_("\nDAR ");
	puthex(MFSPR(19));
	puts_(" DSISR ");
	puthex(MFSPR(18));
	puts_(" LR ");
	puthex(MFSPR(8));
	puts_(" SPRG2 ");
	puthex(MFSPR(274));		/* (the stub's r1) */
	for (;;)
		;
}

extern const u32 vec_stub[], vec_stub_end[];
__asm__(
	"	.text\n"
	"	.globl vec_stub, vec_stub_end, pb_fault\n"
	"vec_stub:\n"
	"	mtsprg 2,1\n"
	"	li 3,0\n"			/* (patched: the vector) */
	"	lis 4,pb_fault@ha\n"
	"	addi 4,4,pb_fault@l\n"
	"	mtctr 4\n"
	"	bctr\n"
	"vec_stub_end:\n"
	"pb_fault:\n"
	"	lis 1,pb_stack@ha\n"
	"	addi 1,1,pb_stack@l\n"
	"	addi 1,1,8192-16\n"
	"	li 0,0\n"
	"	stw 0,0(1)\n"
	"	b pb_fatal\n");

static u32 msr_now(void)
{
	u32 m;

	__asm__ volatile("mfmsr %0" : "=r"(m));
	return m;
}

/* the stubs at physical 0x100-0x2000, by data translation off a moment
 * (the nanokernel may map page 0 read-only), then MSR[IP] off: the
 * vectors ours, at 0 (the kernel's own once it's copied itself there) */
static void vectors(void)
{
	static const u16 v[] = { 0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x800,
				 0x900, 0xA00, 0xC00, 0xD00, 0x1000, 0x2000 };
	u32 i, j, n = vec_stub_end - vec_stub, m = msr_now();

	__asm__ volatile("mtmsr %0\n\tisync" : : "r"(m & ~0x10) : "memory");	/* DR off */
	for (i = 0; i < sizeof v / sizeof v[0]; i++) {
		volatile u32 *p = (volatile u32 *)(u32)v[i];

		for (j = 0; j < n; j++)
			p[j] = j == 1 ? (vec_stub[j] & 0xFFFF0000) | v[i] : vec_stub[j];
		__asm__ volatile("dcbst 0,%0\n\tsync\n\ticbi 0,%0" : : "r"(p) : "memory");
	}
	__asm__ volatile("sync\n\tisync\n\tmtmsr %0\n\tisync" : : "r"((m & ~0x40) | 0x1000) : "memory");
}

/* ---- progress marks: block n, 32 x 16 black at the screen's row 440
 * (0-2 here, 3-7 the kernel's: head_book3s_32.S's NUG_MARK) ---- */

static void mark(int n)
{
	u32 r, i;

	if (!(in.flags & PB_CARD))
		return;
	for (r = 0; r < 16; r++) {
		volatile u32 *p = (volatile u32 *)(in.scr + (440 + r) * in.row + 32 + n * 64);

		for (i = 0; i < 8; i++)
			p[i] = ~0;
		__asm__ volatile("dcbf 0,%0" : : "r"(p) : "memory");
	}
	__asm__ volatile("sync" : : : "memory");
}

#include "nugpal8.h"	/* (pal8) */

/* ---- the 575's interrupts, off ---- */

/* the 601's BAT n (its unified IBATs: 2 and 3 free on the card -- the
 * card test's photo), 8 MB at ea for pa, cache inhibited; 0: off */
static void bat601(int n, u32 ea, u32 pa)
{
	u32 u = ea ? (ea | 0x20 | 0x4 | 0x2) : 0, l = ea ? ((pa & 0xFF800000) | 0x40 | 0x3F) : 0;

	if (n == 2) {
		MTSPR(533, 0); MTSPR(532, u); MTSPR(533, l);
	} else {
		MTSPR(535, 0); MTSPR(534, u); MTSPR(535, l);
	}
	__asm__ volatile("isync" : : : "memory");
}

static void wr8(u32 a, u8 v)
{
	*(volatile u8 *)a = v;
	__asm__ volatile("eieio; sync" : : : "memory");
}

static void wr32(u32 a, u32 v)
{
	*(volatile u32 *)a = v;
	__asm__ volatile("eieio; sync" : : : "memory");
}

static u8 rd8(u32 a)
{
	u8 v = *(volatile u8 *)a;

	__asm__ volatile("eieio; sync" : : : "memory");
	return v;
}

static void scc_wait(void)
{
	volatile int i;

	for (i = 0; i < 200; i++)	/* (the SCC's recovery: a few us) */
		;
}

static void quiet_575(void)
{
	/* the VIAs (VIA1 0x50F00000, VIA2 0x50F02000: registers 0x200
	 * apart; IER 14, IFR 13): every source off, every flag cleared */
	/* (a BAT is 8 MB: 0x50800000's block at 0xD0000000, the VIAs in it
	 * by their low 23 bits) */
	bat601(2, 0xD0000000, 0x50800000);
	{	/* (who's asking: each VIA's IFR and IER, the SCC's RR3 -- its
		 * pending, A's -- and WR9's MIE turned off) */
		u32 scc = 0xD0000000 | (in.scc & 0x7FFFFF), ok = (in.scc >> 23) == (0x50800000 >> 23);

		puts_("\nVIA1 IFR/IER ");
		puthex(rd8(0xD0701A00) << 8 | rd8(0xD0701C00));
		puts_(" VIA2 ");
		puthex(rd8(0xD0703A00) << 8 | rd8(0xD0703C00));
		puts_(" SCC ");
		puthex(in.scc);
		if (ok) {
			rd8(scc + 2);			/* (the register pointer reset) */
			scc_wait();
			wr8(scc + 2, 3);
			scc_wait();
			puts_(" RR3 ");
			puthex(rd8(scc + 2));
			scc_wait();
			wr8(scc + 2, 9);
			scc_wait();
			wr8(scc + 2, 0);		/* (MIE off, no reset) */
			scc_wait();
		}
	}
	wr8(0xD0701C00, 0x7F);
	wr8(0xD0701A00, 0x7F);
	wr8(0xD0703C00, 0x7F);
	wr8(0xD0703A00, 0x7F);
	/* DAFB's (Swatch's) blank interrupt: as stage 2 does for the 68040
	 * (its own on slot F, held till cleared at the chip) */
	bat601(3, 0xE0000000, 0xF9800000);
	wr32(0xE0000104, 0);
	wr32(0xE0000114, 0);
	/* the palette, ours (nugpal8.h: 0 black, 255 white, the console's 16
	 * at 0-15), into DAFB's Antelope DAC itself (+0x200 the index, +0x210
	 * red, green, blue in turn): stage 2's, set through the ROM, didn't
	 * last the card's start, and offb sets none */
	if (in.depth == 8) {
		int i, r, g, b;

		for (i = 0; i < 256; i++) {
			pal8(i, &r, &g, &b);
			wr32(0xE0000200, i);
			wr32(0xE0000210, r);
			wr32(0xE0000210, g);
			wr32(0xE0000210, b);
		}
	}
	bat601(2, 0, 0);
	bat601(3, 0, 0);
}

/* ---- the device tree (a flattened one, version 17) ---- */

static u8 *fdt;
static u32 sp_, strs_n;
static char strs[512];

static void put32(u32 v)
{
	fdt[sp_++] = v >> 24;
	fdt[sp_++] = v >> 16;
	fdt[sp_++] = v >> 8;
	fdt[sp_++] = v;
}

static void pad4(void)
{
	while (sp_ & 3)
		fdt[sp_++] = 0;
}

static u32 str_off(const char *s)
{
	u32 i = 0, n = slen(s);

	while (i < strs_n) {		/* (one of each) */
		u32 m = slen(strs + i);

		if (m == n && !mcmp(strs + i, s, n))
			return i;
		i += m + 1;
	}
	mcpy(strs + strs_n, s, n + 1);
	strs_n += n + 1;
	return i;
}

static void node(const char *name)
{
	put32(1);			/* FDT_BEGIN_NODE */
	mcpy(fdt + sp_, name, slen(name) + 1);
	sp_ += slen(name) + 1;
	pad4();
}

static void end(void)
{
	put32(2);			/* FDT_END_NODE */
}

static void prop(const char *name, const void *v, u32 n)
{
	put32(3);			/* FDT_PROP */
	put32(n);
	put32(str_off(name));
	mcpy(fdt + sp_, v, n);
	sp_ += n;
	pad4();
}

static void prop_u32(const char *name, u32 v)
{
	u8 b[4] = { v >> 24, v >> 16, v >> 8, v };

	prop(name, b, 4);
}

static void prop_u32x2(const char *name, u32 a, u32 b)
{
	u8 c[8] = { a >> 24, a >> 16, a >> 8, a, b >> 24, b >> 16, b >> 8, b };

	prop(name, c, 8);
}

static void prop_str(const char *name, const char *s)
{
	prop(name, s, slen(s) + 1);
}

static u32 make_fdt(void)
{
	u32 hdr = 40, rsv = 40, st = 56, n, sz;

	fdt = (u8 *)in.fdt;
	sp_ = st;
	strs_n = 0;
	node("");
	prop_u32("#address-cells", 1);
	prop_u32("#size-cells", 1);
	prop_str("model", "Macintosh Color Classic, PowerPC Upgrade Card");
	prop_str("compatible", "nugget,stp601");
	node("chosen");
	prop_str("bootargs", in.cmdline);
	prop_str("stdout-path", "/display");
	if (in.flags & PB_CARD)
		prop_u32("nugget,scc", in.scc);	/* (the kernel's first interrupts: setup.c) */
	end();
	node("memory@0");
	prop_str("device_type", "memory");
	prop_u32x2("reg", 0, in.memsize);
	end();
	node("cpus");
	prop_u32("#address-cells", 1);
	prop_u32("#size-cells", 0);
	node("PowerPC,601@0");
	prop_str("device_type", "cpu");
	prop_u32("reg", 0);
	prop_u32("timebase-frequency", (in.flags & PB_CARD) ? 1000000000 : 16600000);
	prop_u32("clock-frequency", in.cpu_hz);
	prop_u32("bus-frequency", in.bus_hz);
	prop_u32("d-cache-block-size", 32);
	prop_u32("i-cache-block-size", 32);
	prop_u32("d-cache-size", 32768);
	prop_u32("i-cache-size", 32768);
	end();
	end();
	node("display");
	prop_str("device_type", "display");
	prop_str("compatible", "display");
	prop_u32x2("reg", in.scr & ~0xFFF, (in.scr & 0xFFF) + in.row * in.h);
	prop_u32("address", in.scr);
	prop_u32("width", in.w);
	prop_u32("height", in.h);
	prop_u32("depth", in.depth);
	prop_u32("linebytes", in.row);
	prop("linux,boot-display", "", 0);
	prop("linux,opened", "", 0);
	end();
	if (in.flags & PB_CARD) {
		/* the card's interrupt: one per 68040 level (platforms/nugget's
		 * domain: the card's ack and IPL registers at 0x53000000) */
		node("pic");
		prop_str("compatible", "nugget,card-ipl");
		prop("interrupt-controller", "", 0);
		prop_u32("#interrupt-cells", 1);
		prop_u32("phandle", 1);
		end();
		/* VIA1: the Cuda (ADB, the clock, PRAM) on its shift register,
		 * level 1 (via-cuda.c finds it by this name) */
		node("via-cuda");
		prop_str("compatible", "cuda");
		prop_u32x2("reg", 0x50F00000, 0x2000);
		prop_u32("interrupts", 1);
		prop_u32("interrupt-parent", 1);
		end();
	}
	end();
	put32(9);			/* FDT_END */
	n = sp_ - st;
	mcpy(fdt + sp_, strs, strs_n);
	sz = sp_ + strs_n;
	/* the header; the memory reservations: none (one empty entry) */
	sp_ = 0;
	put32(0xD00DFEED);
	put32(sz);
	put32(st);		/* off_dt_struct */
	put32(st + n);		/* off_dt_strings */
	put32(rsv);		/* off_mem_rsvmap */
	put32(17);
	put32(16);
	put32(0);		/* boot_cpuid_phys */
	put32(strs_n);
	put32(n);
	for (sp_ = hdr; sp_ < st; )
		fdt[sp_++] = 0;
	/* (to memory: the kernel reads it with the MMU off first) */
	for (n = 0; n < sz; n += 32)
		__asm__ volatile("dcbst 0,%0" : : "r"(fdt + n) : "memory");
	__asm__ volatile("sync" : : : "memory");
	return sz;
}

void pb_main(struct pb_info *p)
{
	mcpy(&in, p, sizeof(in));
	if (in.magic != PB_MAGIC)
		for (;;)
			;
	mark(0);
	cy = in.cy;
	puts_("boot601: native. MSR ");
	puthex(msr_now());
	puts_(" SDR1 ");
	puthex(MFSPR(25));
	puts_(" r1 ");
	{ u32 r1; __asm__ volatile("mr %0,1" : "=r"(r1)); puthex(r1); }
	if (in.flags & PB_CARD) {
		vectors();
		puts_("\nVectors ours, MSR ");
		puthex(msr_now());
		quiet_575();
		puts_(". The 575 quiet.");
		/* the MMU off from here, as the kernel wants it: the
		 * nanokernel fills its hash table only as pages fault (its
		 * handlers ours now), so RAM untouched since boot has no
		 * mapping (the tree's at PB_FDT: a DSI) -- RAM's 1:1 anyway,
		 * and the screen (cached now: putch pushes it out) */
		__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1000) : "memory");
		puts_(" MMU off, MSR ");
		puthex(msr_now());
	}
	mark(1);
	make_fdt();
	mark(2);
	puts_("\nThe tree at ");
	puthex(in.fdt);
	puts_(". The kernel at ");
	puthex(in.kaddr);
	puts_(": ");
	puthex(((u32 *)in.kaddr)[0]);
	puts_("; in.\n");
	/* in: the MMU off (IR, DR), machine checks on (ME: else one's a
	 * checkstop), the vectors at 0 (IP off) -- the kernel's own soon */
	__asm__ volatile(
		"	mtsrr0 %0\n"
		"	mtsrr1 %1\n"
		"	mr 3,%2\n"
		"	li 4,0\n"
		"	li 5,0\n"
		"	sync\n"
		"	isync\n"
		"	rfi\n"
		: : "r"(in.kaddr), "r"(0x1000), "r"(in.fdt) : "r3", "r4", "r5", "memory");
	for (;;)
		;
}

u8 pb_stack[8192] __attribute__((aligned(16)));

__asm__(
	"	.section .text.start,\"ax\"\n"
	"	.globl _start\n"
	"_start:\n"
	"	lwz 4,4(3)\n"			/* (flags & PB_CARD: a block at row 440's start) */
	"	andi. 4,4,1\n"
	"	beq 1f\n"
	"	lwz 4,20(3)\n"			/* scr */
	"	lwz 5,24(3)\n"			/* row */
	"	mulli 6,5,440\n"
	"	add 4,4,6\n"
	"	li 0,16\n"
	"	mtctr 0\n"
	"	li 0,-1\n"
	"0:	stw 0,0(4)\n"
	"	stw 0,4(4)\n"
	"	stw 0,8(4)\n"
	"	stw 0,12(4)\n"
	"	dcbst 0,4\n"
	"	add 4,4,5\n"
	"	bdnz 0b\n"
	"	sync\n"
	"1:	lis 4,__bss_start@ha\n"		/* (the bss cleared: r3 kept) */
	"	addi 4,4,__bss_start@l\n"
	"	lis 5,_end@ha\n"
	"	addi 5,5,_end@l\n"
	"	li 0,0\n"
	"1:	cmplw 4,5\n"
	"	bge 2f\n"
	"	stw 0,0(4)\n"
	"	addi 4,4,4\n"
	"	b 1b\n"
	"2:	lis 1,pb_stack@ha\n"
	"	addi 1,1,pb_stack@l\n"
	"	addi 1,1,8192-16\n"
	"	stw 0,0(1)\n"
	"	bl pb_main\n"
	"3:	b 3b\n"
	"	.text\n");
