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
/* (the routine findings -- the memory's map, its timings, the sums, the
 * registers -- not shown: 0 to see them again. Errors, a fault, a wrong
 * CRC, a memory left short: always, hush cleared for them) */
static int hush = 1;

static void putch(int c)
{
	const u8 *font = (const u8 *)in.font;
	int r, b, x0 = 24 + cx * 8, y0 = 24 + cy * 16;

	if (!font || in.depth != 8 || hush)
		return;
	if (c == '\n') {
		cx = 0;
		cy++;
		return;
	}
	if (y0 + 16 > (int)in.h - 48)		/* (above the bottom) */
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

static void putdec(u32 v)
{
	char b[12];
	int i = 0;

	do
		b[i++] = '0' + v % 10;
	while (v /= 10);
	while (i)
		putch(b[--i]);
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
	hush = 0;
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

/* ---- the RAM above what the card's ROM says (its Gestalt's 36 MB: the
 * LC 575's official most; a Mystic upgrade's 132 MB is all there for the
 * 68040) -- found physically, the MMU off: each megabyte from `from` given
 * a tag of its own (what was there kept), then each read back; one whose
 * tag isn't its own a mirror; one that bus-errors (the 601's machine check:
 * probe_mc, at 0x200 for the while, goes on at probe_resume), none ---- */

volatile u32 probe_err;
u32 probe_rd(u32 a);
void probe_wr(u32 a, u32 v);
extern const u32 probe_mc[];
__asm__(
	"	.text\n"
	"	.globl probe_rd, probe_wr, probe_mc, probe_resume\n"
	"probe_rd:\n"			/* (the line out of the cache first) */
	"	dcbf 0,3\n"
	"	sync\n"
	"	lwz 3,0(3)\n"
	"	sync\n"
	"	isync\n"
	"	b probe_resume\n"
	"probe_wr:\n"
	"	stw 4,0(3)\n"
	"	dcbf 0,3\n"			/* (to the memory itself) */
	"	sync\n"
	"	isync\n"
	"probe_resume:\n"
	"	sync\n"
	"	blr\n"
	"probe_mc:\n"			/* (0x200's: r4, r5 kept in SPRG2, 3) */
	"	mtsprg 2,4\n"
	"	mtsprg 3,5\n"
	"	lis 4,probe_err@ha\n"
	"	li 5,1\n"
	"	stw 5,probe_err@l(4)\n"
	"	lis 4,probe_resume@ha\n"
	"	addi 4,4,probe_resume@l\n"
	"	mtsrr0 4\n"
	"	mfsprg 4,2\n"
	"	mfsprg 5,3\n"
	"	rfi\n");
extern const u32 probe_resume[];

#define PROBE_MAX	256
static u32 probe_old[PROBE_MAX];

static void vec_put(u32 at, u32 insn)
{
	*(volatile u32 *)at = insn;
	__asm__ volatile("dcbst 0,%0\n\tsync\n\ticbi 0,%0\n\tsync\n\tisync" : : "r"(at) : "memory");
}

/* (after each tag, every megabyte below checked: the ROM's own as they
 * were, the new ones their tags -- a write that changed one, a mirror,
 * ends it; all put back, last first) */
static u32 low_was[PROBE_MAX];

static u32 ram_run(u32 from, u32 to, u32 off)
{
	u32 a, n = 0, k, nlow = from >> 20, ok = 1, was = *(volatile u32 *)0x200;

	if (nlow > PROBE_MAX)
		return 0;
	vec_put(0x200, 0x48000002 | ((u32)probe_mc & 0x03FFFFFC));	/* (ba probe_mc) */
	for (k = 0; k < nlow; k++)
		low_was[k] = probe_rd((k << 20) + off);
	for (a = from; a < to && n < PROBE_MAX && ok; a += 0x100000) {
		probe_err = 0;
		probe_old[n] = probe_rd(a + off);
		if (probe_err)
			break;
		probe_wr(a + off, 0x4E554700 ^ a);
		n++;
		if (probe_err || probe_rd(a + off) != (0x4E554700 ^ a) || probe_err)
			ok = 0;
		for (k = 0; k < nlow && ok; k++)
			if (probe_rd((k << 20) + off) != low_was[k])
				ok = 0;
		for (k = 0; k + 1 < n && ok; k++)
			if (probe_rd(from + (k << 20) + off) != (0x4E554700 ^ (from + (k << 20))))
				ok = 0;
	}
	k = ok ? n : n - 1;		/* (the last, if it failed, not RAM) */
	while (n--) {
		probe_err = 0;
		probe_wr(from + (n << 20) + off, probe_old[n]);
	}
	vec_put(0x200, was);
	return k << 20;
}

/* every megabyte from..to tagged first, then read: what each holds, as
 * runs ("04-23" its own, "24-43=04" another's from 04 on, "x" none) --
 * how the controller decodes. All put back, last first. */
static void ram_map(u32 from, u32 to, u32 off)
{
	u32 n = (to - from) >> 20, k, got[PROBE_MAX], was = *(volatile u32 *)0x200;
	int runs = 0;

	if (n > PROBE_MAX)
		n = PROBE_MAX;
	vec_put(0x200, 0x48000002 | ((u32)probe_mc & 0x03FFFFFC));
	for (k = 0; k < n; k++) {
		probe_err = 0;
		probe_old[k] = probe_rd(from + (k << 20) + off);
		probe_wr(from + (k << 20) + off, 0x4E554700 ^ (k + (from >> 20)));
	}
	for (k = 0; k < n; k++) {
		u32 v;

		probe_err = 0;
		v = probe_rd(from + (k << 20) + off) ^ 0x4E554700;
		got[k] = probe_err || v > 0x3FF ? ~0u : v;
	}
	for (k = n; k--; ) {
		probe_err = 0;
		probe_wr(from + (k << 20) + off, probe_old[k]);
	}
	vec_put(0x200, was);
	puts_("\nMap:");
	for (k = 0; k < n; ) {
		u32 a = k + (from >> 20), j = k + 1;

		if (got[k] == ~0u) {
			while (j < n && got[j] == ~0u)
				j++;
		} else
			while (j < n && got[j] != ~0u && got[j] == got[k] + (j - k))
				j++;
		if (runs && runs % 6 == 0)
			puts_("\n    ");
		putch(' ');
		putdec(a);
		putch('-');
		putdec(a + (j - k) - 1);
		if (got[k] == ~0u)
			puts_("=x");
		else if (got[k] != a) {
			putch('=');
			putdec(got[k]);
		}
		runs++;
		k = j;
	}
}

/* ---- the SIMM's 64 Mbit chips ----
 *
 * The LC 575's memory controller, MEMCjr (0x50F0E000; Apple's
 * HardwarePrivateEqu.a, its djMEMC's layout): five banks' registers at
 * +4..+0x14, each a bank's start in megabytes (10 bits) and bit 10 its
 * chips' kind (set: 64 Mbit); the top of RAM, in megabytes less one, at
 * +0x2C. Its registers are 6 bits wide: a value's upper 6 bits written
 * first to +0x7C, then its lower 6 to the register (the LC 575's ROM, at
 * ROM $A05EA: SizeMem's MEMCjr merge; MAME's djmemc.cpp holds +0x7C so).
 * Read back, a register gives its low 6 bits.
 *
 * The 575's ROM sizes a bank in the 64 Mbit mode when it fails as 16
 * Mbit (ROM $A058C), so a 128 MB SIMM (two banks of 64 MB) gives the
 * 68040 132 MB. The card's ROM sizes RAM in its own PowerPC code and
 * leaves the banks 16 Mbit: 16 MB of each, 36 MB in all. Here they're
 * set as the 575's ROM sets them, and tried, from bank 0 (the soldered
 * 4 MB, untouched): a bank's kind changed, what it held is scrambled --
 * so boot601 runs from bank 0 (pb.ld), and the kernel's there too,
 * gzip'd, till it's unpacked after. If the tags don't hold, the card's
 * settings go back as they were.
 */
#define MEMC		0x50F0E000
#define MEMC_IO		0xD070E000	/* (bat601's window) */
#define GZ_LOW		0x00004000	/* the gzip'd kernel, in bank 0 */
#define GZ_MAX		(0x00380000 - GZ_LOW)

static void bat601(int n, u32 ea, u32 pa);

/* bank n of the 601's (2, 3) on, 8 MB at ea for pa, wim its upper's WIM
 * bits (0x20 cache inhibited, 0x10 coherent) */
static void bat601w(int n, u32 ea, u32 pa, u32 wim)
{
	u32 u = (ea & 0xFF800000) | wim | 0x4 | 0x2, l = (pa & 0xFF800000) | 0x40 | 0x3F;

	if (n == 2) {
		MTSPR(533, 0); MTSPR(532, u); MTSPR(533, l);
	} else {
		MTSPR(535, 0); MTSPR(534, u); MTSPR(535, l);
	}
	__asm__ volatile("isync" : : : "memory");
}

/* MEMCjr's registers set (n of them: offset, 12-bit value), the MMU off
 * but for data through two BATs -- MEMCjr's, inhibited, and bank 0's
 * first 8 MB, cached (the stack, these): nothing else touched meanwhile
 * (the nanokernel's page table is in the SIMM) */
static void memc_set(const u32 *ov, int n)
{
	int i;

	bat601w(2, 0xD0000000, 0x50800000, 0x20);
	bat601w(3, 0x00000000, 0x00000000, 0x10);
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1010) : "memory");	/* ME, DR */
	for (i = 0; i < n; i++) {
		*(volatile u32 *)(MEMC_IO + 0x7C) = ov[2 * i + 1] >> 6;
		__asm__ volatile("eieio; sync" : : : "memory");
		*(volatile u32 *)(MEMC_IO + ov[2 * i]) = ov[2 * i + 1] & 0x3F;
		__asm__ volatile("eieio; sync" : : : "memory");
	}
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1000) : "memory");
	bat601(2, 0, 0);
	bat601(3, 0, 0);
}

/* its registers' low 6 bits: the banks' starts (MB, mod 64), the top */
static void memc_get(u32 *r)
{
	int i;

	bat601w(2, 0xD0000000, 0x50800000, 0x20);
	bat601w(3, 0x00000000, 0x00000000, 0x10);
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1010) : "memory");
	for (i = 0; i < 5; i++)
		r[i] = *(volatile u32 *)(MEMC_IO + 4 + 4 * i) & 0x3F;
	r[5] = *(volatile u32 *)(MEMC_IO + 0x2C) & 0x3F;
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1000) : "memory");
	bat601(2, 0, 0);
	bat601(3, 0, 0);
}

static u32 ram_run(u32 from, u32 to, u32 off);

static void memc_show(const char *what)
{
	u32 r[6];
	int i;

	memc_get(r);
	puts_(what);
	for (i = 0; i < 5; i++) {
		putch(' ');
		puthex(r[i]);
	}
	puts_(" top ");
	puthex(r[5]);
}

/* a plain sum, to see what changed (the kernel's gzip'd copy) */
static u32 sum32(const u32 *p, u32 n)
{
	u32 s = 0, i;

	for (i = 0; i < n / 4; i++)
		s = (s << 1 | s >> 31) + p[i];
	return s;
}

/* the SIMM's banks as the 575's ROM has them: the RAM's size after */
/* MEMCjr's first 16 registers whole: a register read leaves its upper 6
 * bits in +0x7C (the 575's ROM at $A05F0 reads them so) */
static u32 memc_v[16];

static void memc_full(const char *what)
{
	u32 *v = memc_v;
	int i;

	bat601w(2, 0xD0000000, 0x50800000, 0x20);
	bat601w(3, 0x00000000, 0x00000000, 0x10);
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1010) : "memory");
	for (i = 0; i < 16; i++) {
		u32 lo = *(volatile u32 *)(MEMC_IO + 4 * i), hi;

		__asm__ volatile("eieio; sync" : : : "memory");
		hi = *(volatile u32 *)(MEMC_IO + 0x7C);
		v[i] = (hi & 0x3F) << 6 | (lo & 0x3F);
	}
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1000) : "memory");
	bat601(2, 0, 0);
	bat601(3, 0, 0);
	puts_(what);
	for (i = 0; i < 16; i++) {
		static const char hx[] = "0123456789ABCDEF";

		putch(' ');
		putch(hx[v[i] >> 8 & 15]);
		putch(hx[v[i] >> 4 & 15]);
		putch(hx[v[i] & 15]);
	}
}

static u32 gz_size, gz_sum;		/* (the gzip'd kernel's, in bank 0) */

/* what boot601 found, for Linux's command line (/proc/cmdline): the
 * timing kept, the kernel's CRC and, if it's wrong, its 512 KB sums */
static char note[400];
static u32 note_n, note_crc;		/* (where the CRC's part starts) */

static void note_s(const char *t)
{
	while (*t && note_n < sizeof(note) - 1)
		note[note_n++] = *t++;
	note[note_n] = 0;
}

static void note_x(u32 v)
{
	int sh;

	for (sh = 28; sh >= 0 && note_n < sizeof(note) - 1; sh -= 4)
		note[note_n++] = "0123456789ABCDEF"[(v >> sh) & 15];
	note[note_n] = 0;
}

static void pt_io(int b, int w, u32 *r);
static u32 timing_errs(u32 ksize, u32 ksum);

/* the bus's timings, the 575's ROM's tables by its clock ($49BC, $4A28,
 * $4A30, $4A34): the card's ROM leaves the 25 MHz column on the 575's 33
 * MHz bus. Each tried; the first without errors kept, the 68040's first */
static void memc_timing(void)
{
	static const struct { u32 cfg, ref; int pb, pw; const char *name; } tm[] = {
		{ 0x0DC, 0x1E7, 0, 0x0D5, "\n 33 MHz (the 68040's):" },
		{ 0x0DC, 0x1E7, -1, 0, "\n 0DC 1E7, PrimeTime the card's:" },
		{ 0x0DC, 0x16B, -1, 0, "\n 0DC 16B:" },
		{ 0x01A, 0x16B, 1, 0x1E0, "\n 25 MHz (the card's):" },
	};
	u32 pc[2], pt[2], e[4], best = 0, i, v[4];

	pt_io(-1, 0, pc);			/* (the card's) */
	puts_("\nPrimeTime ");
	puthex(pc[0]);
	putch(' ');
	puthex(pc[1]);
	for (i = 0; i < 4; i++) {
		v[0] = 0x30, v[1] = tm[i].cfg, v[2] = 0x34, v[3] = tm[i].ref;
		memc_set(v, 2);
		if (tm[i].pb >= 0)
			pt_io(tm[i].pb, tm[i].pw, pt);
		else
			pt_io(pc[0] & 1, pc[1], pt);
		puts_(tm[i].name);
		e[i] = timing_errs(gz_size, gz_sum);
		if (e[i] < e[best])
			best = i;
		if (!e[i])
			break;
	}
	if (i == 4) {
		i = best;
		hush = 0;
		puts_("\nEvery memory timing had errors; kept the fewest's (");
		putdec(e[i]);
		puts_(").");
		hush = 1;
	}
	puts_("\n Kept: ");
	puts_(tm[i].name + 2);
	note_s(" nugget.memc=");
	note_x(i);
	note_s(",");
	note_x(e[i]);
	note_crc = note_n;
	v[0] = 0x30, v[1] = tm[i].cfg, v[2] = 0x34, v[3] = tm[i].ref;
	memc_set(v, 2);
	if (tm[i].pb >= 0)
		pt_io(tm[i].pb, tm[i].pw, pt);
	else
		pt_io(pc[0] & 1, pc[1], pt);
}

/* PrimeTime's two timing registers (the 575's ROM at $4986: a byte at
 * 0x50F18000, bit 0 its table's at $4A30; a halfword at 0x50F18600, its
 * table's at $4A34 -- by the bus's clock, as MEMCjr's), through bat601's
 * window: set if b >= 0, read into r[2] */
static void pt_io(int b, int w, u32 *r)
{
	volatile u8 *p8 = (volatile u8 *)(MEMC_IO - 0x50F0E000 + 0x50F18000);
	volatile u16 *p16 = (volatile u16 *)(MEMC_IO - 0x50F0E000 + 0x50F18600);

	bat601w(2, 0xD0000000, 0x50800000, 0x20);
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1010) : "memory");
	if (b >= 0) {
		*p8 = (*p8 & ~1) | b;
		__asm__ volatile("eieio; sync" : : : "memory");
		*p16 = w;
		__asm__ volatile("eieio; sync" : : : "memory");
	}
	r[0] = *p8;
	r[1] = *p16;
	__asm__ volatile("sync\n\tmtmsr %0\n\tisync" : : "r"(0x1000) : "memory");
	bat601(2, 0, 0);
}

/* the data cache's lines for [a, a + n) written back and dropped: what's
 * read next comes from the RAM */
static void flush_range(u32 a, u32 n)
{
	u32 e = a + n;

	for (a &= ~31u; a < e; a += 32)
		__asm__ volatile("dcbf 0,%0" : : "r"(a) : "memory");
	__asm__ volatile("sync" : : : "memory");
}

static u32 bad_at, bad_xor;

/* n bytes at a written with a pattern of their addresses, flushed and read
 * back, twice (the pattern, then its inverse): the words wrong */
static u32 ram_errs(u32 a, u32 n, u32 seed)
{
	u32 errs = 0, pass;

	for (pass = 0; pass < 2; pass++) {
		u32 x = pass ? ~seed : seed, p;

		for (p = a; p < a + n; p += 4)
			*(volatile u32 *)p = (p * 0x9E3779B1u) ^ x;
		flush_range(a, n);
		for (p = a; p < a + n; p += 4) {
			u32 v = *(volatile u32 *)p, w = (p * 0x9E3779B1u) ^ x;

			if (v != w) {
				if (!errs)
					bad_at = p, bad_xor = v ^ w;
				errs++;
			}
		}
		flush_range(a, n);
	}
	return errs;
}

/* one timing tried: bank 0's free part, the gzip'd kernel there summed
 * again from the RAM, 4 MB in each 16 of the SIMM */
static u32 timing_errs(u32 ksize, u32 ksum)
{
	u32 e0, es = 0, eg = 0, i, ba = 0, bx = 0;

	u32 b0 = (GZ_LOW + ksize + 0x7FFF) & ~0x7FFFu;	/* (past the kernel) */

	e0 = b0 < 0x370000 ? ram_errs(b0, 0x380000 - b0, 0x5A5A0F0F) : 0;
	if (e0)
		ba = bad_at, bx = bad_xor;
	for (i = 0; i < 4; i++) {
		flush_range(GZ_LOW, ksize);
		if (sum32((const u32 *)GZ_LOW, ksize) != ksum)
			eg++;
	}
	for (i = 4; i < 132; i += i == 20 ? 4 : i == 24 ? 12 : 16) {
		/* (4 MB in each 16, and 24-32 whole: where the kernel goes) */
		u32 n = i == 24 ? 8 : 4, e = ram_errs(i << 20, n << 20, 0xC3A50F96 + i);

		if (e && !es && !e0)
			ba = bad_at, bx = bad_xor;
		es += e;
	}
	puts_(" bank 0 ");
	putdec(e0);
	puts_(", the kernel's sums ");
	putdec(eg);
	puts_(" of 4, the SIMM ");
	putdec(es);
	if (e0 + es) {
		puts_(" (");
		puthex(ba);
		putch(' ');
		puthex(bx);
		putch(')');
	}
	return e0 + es + eg;
}

static u32 memc_64mbit(u32 memsize)
{
	/* (the 68040's, as the 575's ROM leaves them with a 128 MB SIMM,
	 * read whole by memcregs: bank 0 0x400, 1 at 4, 2 at 68, 3 and 4 at
	 * 132, the top 0x483 -- bit 10 in bank 0's and the top's, not the
	 * SIMM's banks'. A: all but bank 0's (boot601 runs there); B: bank
	 * 0's too, if A's not enough) */
	static const u32 a[] = { 0x08, 0x004, 0x0C, 0x044, 0x10, 0x084, 0x14, 0x084, 0x2C, 0x483 };
	/* (and first its timing: the card's ROM leaves the config register
	 * at 0x01A, the 575 ROM's for a 25 MHz bus (ROM $49BC's table), on
	 * the 575's 33 MHz one -- the 68040's 0x0DC; the card's refresh kept,
	 * the more often) */
	static const u32 t[] = { 0x30, 0x0DC };
	static const u32 b[] = { 0x04, 0x400 };
	/* (C: the interleave register, the 68040's 0x560; D: banks 5-9, its
	 * 0x7FF) */
	static const u32 c[] = { 0x00, 0x560 };
	static const u32 d[] = { 0x18, 0x7FF, 0x1C, 0x7FF, 0x20, 0x7FF, 0x24, 0x7FF, 0x28, 0x7FF };
	static const struct { const u32 *v; int n; const char *name; } st[] = {
		{ a, 5, "\nA    " }, { b, 1, "\nB    " }, { c, 1, "\nC    " }, { d, 5, "\nD    " },
	};
	u32 card[24], r[6], got;
	int i, step;

	memc_full("\nMEMCjr");
	memc_get(r);
	if (r[0] != 0 || r[1] != 4 || r[2] != 20 || r[3] != 36 || r[4] != 36) {
		hush = 0;
		puts_("\nThe memory isn't laid out as the card's: left at ");
		putdec(memsize >> 20);
		puts_(" MB.");
		hush = 1;
		return memsize;
	}
	/* (the card's own, whole, to put back: +0 to the top, 0x2C) */
	for (i = 0; i < 11; i++) {
		card[2 * i] = 4 * i;
		card[2 * i + 1] = memc_v[i];
	}
	card[22] = 0x2C;
	card[23] = memc_v[11];
	{	/* (the cache emptied of the SIMM's lines first: 128 KB of bank
		 * 0's read, four times the 601's 32 KB -- a dirty one cast out
		 * after would go where the new layout puts it) */
		volatile u32 *c = (volatile u32 *)0x300000;
		u32 sum = 0;

		for (i = 0; i < 0x20000 / 4; i += 8)
			sum += c[i];
		__asm__ volatile("sync" : : "r"(sum) : "memory");
	}
	memc_set(t, 1);
	for (step = 0; step < 4; step++) {
		memc_set(st[step].v, st[step].n);
		memc_full(st[step].name);
		ram_map(4 << 20, 132 << 20, 0x1F0);
		got = ram_run(4 << 20, 132 << 20, 0x1F0);
		puts_(" run ");
		puthex(got);
		if (got == 128 << 20) {
			puts_(": 132 MB in all");
			memc_timing();
			return 132 << 20;
		}
	}
	memc_set(card, 12);
	hush = 0;
	puts_("\nThe SIMM didn't come up whole: the card's own memory, ");
	putdec(memsize >> 20);
	puts_(" MB.");
	hush = 1;
	memc_full("\nBack ");
	return memsize;
}

/* ---- the kernel, gzip'd (RFC 1952, its deflate RFC 1951): puff's
 * inflate, as NugWrite's (writer/zip.c) ---- */

struct inf {
	const u8 *s;
	u32 sn, si;
	u8 *d;
	u32 dn, di;
	u32 bits;
	int nb;
	int bad;
};

static int ibits(struct inf *z, int n)
{
	u32 v = z->bits;

	while (z->nb < n) {
		if (z->si >= z->sn) {
			z->bad = 1;
			return 0;
		}
		v |= (u32)z->s[z->si++] << z->nb;
		z->nb += 8;
	}
	z->bits = v >> n;
	z->nb -= n;
	return v & ((1u << n) - 1);
}

struct huff { short count[16]; short sym[288]; };

static u32 inf_si, inf_di, inf_why, inf_a, inf_b;
#define WHY(n, a, b) (inf_why = (n), inf_a = (a), inf_b = (b), -1)


static int decode(struct inf *z, const struct huff *h)
{
	int code = 0, first = 0, index = 0, len, c;

	for (len = 1; len < 16; len++) {
		code |= ibits(z, 1);
		c = h->count[len];
		if (code - c < first)
			return h->sym[index + (code - first)];
		index += c;
		first += c;
		first <<= 1;
		code <<= 1;
		if (z->bad)
			return -1;
	}
	z->bad = 1;
	return -1;
}

static void build(struct huff *h, const u8 *len, int n)
{
	short offs[16];
	int i;

	for (i = 0; i < 16; i++)
		h->count[i] = 0;
	for (i = 0; i < n; i++)
		h->count[len[i]]++;
	h->count[0] = 0;
	offs[1] = 0;
	for (i = 1; i < 15; i++)
		offs[i + 1] = offs[i] + h->count[i];
	for (i = 0; i < n; i++)
		if (len[i])
			h->sym[offs[len[i]]++] = i;
}

static const u16 lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const u8 lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const u16 dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
	257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const u8 dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(struct inf *z, const struct huff *lh, const struct huff *dh)
{
	for (;;) {
		int sy = decode(z, lh);

		if (sy < 0 || z->bad)
			return WHY(1, sy, z->bad);
		if (sy < 256) {
			if (z->di >= z->dn)
				return WHY(2, sy, z->dn);
			z->d[z->di++] = sy;
		} else if (sy == 256) {
			return 0;
		} else {
			int len, dist;

			sy -= 257;
			if (sy >= 29)
				return WHY(3, sy, 0);
			len = lbase[sy] + ibits(z, lext[sy]);
			sy = decode(z, dh);
			if (sy < 0 || sy >= 30)
				return WHY(4, sy, len);
			dist = dbase[sy] + ibits(z, dext[sy]);
			if ((u32)dist > z->di || z->di + len > z->dn)
				return WHY(5, dist, len);
			while (len--) {
				z->d[z->di] = z->d[z->di - dist];
				z->di++;
			}
		}
	}
}

static struct huff lh, dh;

static int inflate_z(struct inf *zp);

static int inflate(const u8 *src, u32 slen, u8 *dst, u32 dlen)
{
	struct inf z = { src, slen, 0, dst, dlen, 0, 0, 0, 0 };
	int r = inflate_z(&z);

	inf_si = z.si;
	inf_di = z.di;
	return r;
}

static int inflate_z(struct inf *zp)
{
#define z (*zp)
	int last;

	do {
		int type;

		last = ibits(&z, 1);
		type = ibits(&z, 2);
		if (z.bad)
			return -1;
		if (type == 0) {
			u32 n;

			z.bits = 0, z.nb = 0;
			if (z.si + 4 > z.sn)
				return -1;
			n = z.s[z.si] | z.s[z.si + 1] << 8;
			z.si += 4;
			if (z.si + n > z.sn || z.di + n > z.dn)
				return -1;
			mcpy(z.d + z.di, z.s + z.si, n);
			z.si += n, z.di += n;
		} else if (type == 1) {
			u8 l[288];
			int i;

			for (i = 0; i < 144; i++) l[i] = 8;
			for (; i < 256; i++) l[i] = 9;
			for (; i < 280; i++) l[i] = 7;
			for (; i < 288; i++) l[i] = 8;
			build(&lh, l, 288);
			for (i = 0; i < 30; i++) l[i] = 5;
			build(&dh, l, 30);
			if (codes(&z, &lh, &dh))
				return -1;
		} else if (type == 2) {
			static const u8 ord[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			u8 l[320];
			int nlen = ibits(&z, 5) + 257, ndist = ibits(&z, 5) + 1, ncode = ibits(&z, 4) + 4, i;

			if (nlen > 286 || ndist > 30)
				return -1;
			for (i = 0; i < 19; i++)
				l[i] = 0;
			for (i = 0; i < ncode; i++)
				l[ord[i]] = ibits(&z, 3);
			build(&lh, l, 19);
			for (i = 0; i < nlen + ndist; ) {
				int sy = decode(&z, &lh), rep = 0, v = 0;

				if (sy < 0)
					return -1;
				if (sy < 16) {
					l[i++] = sy;
					continue;
				}
				if (sy == 16) {
					if (!i)
						return -1;
					v = l[i - 1];
					rep = 3 + ibits(&z, 2);
				} else if (sy == 17)
					rep = 3 + ibits(&z, 3);
				else
					rep = 11 + ibits(&z, 7);
				if (i + rep > nlen + ndist)
					return -1;
				while (rep--)
					l[i++] = v;
			}
			build(&lh, l, nlen);
			build(&dh, l + nlen, ndist);
			if (codes(&z, &lh, &dh))
				return -1;
		} else
			return -1;
	} while (!last);
	return z.di;
#undef z
}

/* a gzip'd kernel at g (n bytes) to dst: its size, or 0 */
static u32 gunzip(const u8 *g, u32 n, u8 *dst, u32 room)
{
	u32 i = 10, size;
	int got;

	if (n < 18 || g[0] != 0x1F || g[1] != 0x8B || g[2] != 8)
		return 0;
	if (g[3] & 4)				/* FEXTRA */
		i += 2 + (g[10] | g[11] << 8);
	if (g[3] & 8)				/* FNAME */
		while (i < n && g[i++])
			;
	if (g[3] & 16)				/* FCOMMENT */
		while (i < n && g[i++])
			;
	if (g[3] & 2)				/* FHCRC */
		i += 2;
	size = g[n - 4] | g[n - 3] << 8 | g[n - 2] << 16 | (u32)g[n - 1] << 24;
	inf_why = 0;
	if (size > room)
		return 0;
	got = inflate(g + i, n - 8 - i, dst, size);
	puts_(" size ");
	puthex(size);
	puts_(" got ");
	puthex(got);
	if (got != (int)size)
		return 0;
	{	/* (its CRC-32, the trailer's: a bit wrong in what's written
		 * shows only here) */
		static u32 tab[256];
		u32 c, k, want = g[n - 8] | g[n - 7] << 8 | g[n - 6] << 16 | (u32)g[n - 5] << 24;

		for (k = 0; k < 256; k++) {
			c = k;
			for (int j = 0; j < 8; j++)
				c = c & 1 ? 0xEDB88320 ^ c >> 1 : c >> 1;
			tab[k] = c;
		}
		c = ~0u;
		for (k = 0; k < size; k++)
			c = tab[(c ^ dst[k]) & 0xFF] ^ c >> 8;
		c = ~c;
		if (c != want) {
			hush = 0;
			puts_("\nThe kernel's CRC ");
			puthex(c);
			puts_(" not ");
			puthex(want);
			puts_("\n  512 KB sums:");
			note_n = note_crc;	/* (the last try's only) */
			note_s(" nugget.crc=bad,");
			note_x(c);
			note_s(" nugget.sums=");
			for (k = 0; k < size; k += 0x80000) {
				u32 m = size - k < 0x80000 ? size - k : 0x80000, v = sum32((const u32 *)(dst + k), m);

				if (k == 0x380000)
					puts_("\n  ");
				putch(' ');
				puthex(v);
				if (k)
					note_s(",");
				note_x(v);
			}
			inf_why = 6, inf_a = c, inf_b = want;
			hush = 1;
			return 0;
		}
		puts_(", CRC good:");
		note_n = note_crc;
		note_s(" nugget.crc=good");
	}
	return size;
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
	/* VIA1's alternate mapping, as the 68040's Linux (via.c's
	 * via_alt_mapping, the Quadras'): port B's bit 6 an output, low --
	 * VIA1 to level 6, level 3 the "Ethernet" slot's own (the Comm
	 * Slot card's: platforms/nugget's smc91x) */
	wr8(0xD0700400, rd8(0xD0700400) | 0x40);
	wr8(0xD0700000, rd8(0xD0700000) & ~0x40);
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

/*
 * A seed for the kernel's random pool ("rng-seed", in /chosen: credited at
 * boot, random.trust_bootloader) -- else getrandom() can block for good: in
 * QEMU's G3 the time base is too coarse for the kernel's own jitter test,
 * and mbedTLS (Dillo, NugMail) waits on it. Its stuff: the decrementer
 * (the 601's and the G3's) sampled through a walk of 1 MB of RAM -- cache
 * misses and DRAM refresh against it -- and that RAM's
 * contents (DRAM's power-on garbage, what the 68040 left), mixed in.
 */
static u32 clock32(void)
{
	u32 v;

	__asm__ volatile("mfdec %0" : "=r"(v));	/* (the 601's and the G3's) */
	return v;
}

static void rng_seed(u32 *w, u32 n)
{
	const volatile u32 *m = (const volatile u32 *)(in.memsize - 0x200000);
	u32 i, h = 0x9E3779B9u ^ clock32(), t0 = clock32();

	for (i = 0; i < n; i++)
		w[i] = 0;
	for (i = 0; i < 0x40000; i++) {	/* (1 MB, a long at a time) */
		h = (h ^ m[(i * 37) & 0x3FFFF]) * 0x01000193u;
		h ^= h >> 15;
		if ((i & 255) == 255) {		/* (the clock's jitter, now and then) */
			u32 t = clock32();

			h = (h ^ (t - t0)) * 0x85EBCA6Bu;
			t0 = t;
		}
		w[i % n] ^= h + i;
	}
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
	{	/* (the command line, and what boot601 found after it) */
		static char args[sizeof(in.cmdline) + sizeof(note)];
		u32 k = 0, j;

		for (j = 0; in.cmdline[j] && j < sizeof(in.cmdline); j++)
			args[k++] = in.cmdline[j];
		for (j = 0; note[j]; j++)
			args[k++] = note[j];
		args[k] = 0;
		prop_str("bootargs", args);
	}
	prop_str("stdout-path", "/display");
	{
		u32 seed[16];

		rng_seed(seed, 16);
		prop("rng-seed", seed, sizeof(seed));
	}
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
	if (in.depth == 8)	/* (offb's palette: DAFB's DAC, its index) */
		prop_u32("nugget,dac", 0xF9800200);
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
		 * level 6 with the alternate mapping (quiet_575) (via-cuda.c
		 * finds it by this name) */
		node("via-cuda");
		prop_str("compatible", "cuda");
		prop_u32x2("reg", 0x50F00000, 0x2000);
		prop_u32("interrupts", (in.flags & PB_CARD) ? 6 : 1);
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
	if (in.font) {			/* (stage 2's font: here, in bank 0) */
		static u8 font[4096];

		mcpy(font, (const void *)in.font, sizeof(font));
		in.font = (u32)font;
	}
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
		/* the kernel, gzip'd, to bank 0 (GZ_LOW); then the SIMM's
		 * banks set 64 Mbit if they'll take it, the RAM's size from
		 * them; unpacked below, to where stage 2 read it */
		if (((u8 *)in.kaddr)[0] == 0x1F && in.ksize <= GZ_MAX) {
			u32 s0 = sum32((u32 *)in.kaddr, in.ksize), s1;

			mcpy((void *)GZ_LOW, (void *)in.kaddr, in.ksize);
			s1 = sum32((u32 *)GZ_LOW, in.ksize);
			gz_size = in.ksize, gz_sum = s1;
			puts_("\nThe kernel's sum ");
			puthex(s0);
			puts_(", in bank 0 ");
			puthex(s1);
			in.memsize = memc_64mbit(in.memsize);
			puts_("\nAfter: in bank 0 ");
			puthex(sum32((u32 *)GZ_LOW, in.ksize));
		} else
			puts_("\nThe kernel's not gzip'd: the RAM left at the card's");
	}
	{	/* (gzip'd: unpacked to in.kaddr -- from bank 0 on the card,
		 * from where it was read in QEMU's harness) */
		const u8 *g = (in.flags & PB_CARD) ? (const u8 *)GZ_LOW : (const u8 *)in.kaddr;

		if (g[0] == 0x1F && g[1] == 0x8B) {
			u32 n;

			hush = 0;
			puts_("Unpacking Linux...");
			hush = 1;
			if (!(in.flags & PB_CARD)) {	/* (not over itself) */
				mcpy((void *)(in.kaddr + 0x01000000), g, in.ksize);
				g = (const u8 *)(in.kaddr + 0x01000000);
			}
			n = gunzip(g, in.ksize, (u8 *)in.kaddr, in.memsize - in.kaddr - 0x100000);
			for (int tries = 1; !n && tries < 5 && !(inf_why == 6 && tries >= 2); tries++) {
				puts_(" why ");
				puthex(inf_why);
				puts_(" in ");
				puthex(inf_si);
				puts_("; bank 0 ");
				puthex(sum32((const u32 *)g, in.ksize));
				puts_("\n again:");
				flush_range(0, 0x400000);	/* (bank 0 from the RAM again:
								 * the tables, the code -- a line
								 * read wrong kept in the cache
								 * would fail it the same way) */
				n = gunzip(g, in.ksize, (u8 *)in.kaddr, in.memsize - in.kaddr - 0x100000);
			}
			if (!n && inf_why == 6) {
				/* (all of it, but its CRC wrong: run it anyway -- the
				 * sums above say where) */
				n = g[in.ksize - 4] | g[in.ksize - 3] << 8 | g[in.ksize - 2] << 16 |
				    (u32)g[in.ksize - 1] << 24;
				hush = 0;
				puts_("\n Its CRC wrong: run anyway, ");
			}
			if (!n) {
				hush = 0;
				puts_("\nThe kernel won't unpack: stopped. In ");
				puthex(inf_si);
				puts_(" out ");
				puthex(inf_di);
				puts_(" of ");
				puthex(in.ksize);
				puts_("\n why ");
				puthex(inf_why);
				putch(' ');
				puthex(inf_a);
				putch(' ');
				puthex(inf_b);
				for (;;)
					;
			}
			puthex(n);
			puts_(" bytes");
			for (u32 k = 0; k < n; k += 32)		/* (to memory: the kernel runs it,
								 * its first part, as it copies itself) */
				__asm__ volatile("dcbst 0,%0" : : "r"(in.kaddr + k) : "memory");
			__asm__ volatile("sync" : : : "memory");
		}
	}
	hush = 0;
	puts_("\n");
	putdec(in.memsize >> 20);
	puts_(" MB. Into Linux.\n");
	hush = 1;
	make_fdt();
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
	"1:	lis 4,__load@ha\n"		/* (.low to PB_LOW: r3 kept) */
	"	addi 4,4,__load@l\n"
	"	lis 5,__low@ha\n"
	"	addi 5,5,__low@l\n"
	"	lis 6,__low_end@ha\n"
	"	addi 6,6,__low_end@l\n"
	"4:	cmplw 5,6\n"
	"	bge 5f\n"
	"	lwz 0,0(4)\n"
	"	stw 0,0(5)\n"
	"	dcbst 0,5\n"
	"	icbi 0,5\n"
	"	addi 4,4,4\n"
	"	addi 5,5,4\n"
	"	b 4b\n"
	"5:	sync\n"
	"	isync\n"
	"	lis 4,__bss_start@ha\n"		/* (the bss cleared: r3 kept) */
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
	"	lis 4,pb_main@ha\n"		/* (far: in .low) */
	"	addi 4,4,pb_main@l\n"
	"	mtctr 4\n"
	"	bctrl\n"
	"3:	b 3b\n"
	"	.text\n");
