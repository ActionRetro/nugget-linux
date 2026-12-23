/*
 * cardtest.c: the first native code on the Color Classic's PowerPC 601
 * (ppc/NOTES.md, step 2). mac030's stage 2, run by the card's ROM in its
 * 68k emulator, sees a PowerPC (Gestalt 'sysa' 2), copies this to
 * CT_ADDR and goes in by the nanokernel's back door ('Gary', RESET: start.S's
 * enter_ppc). We come here native, supervisor, interrupts off, the
 * nanokernel's MMU on, r3 the 68k side's struct ct_info. Shown below its
 * lines on the screen:
 *   - the 601's registers: PVR, MSR, HID0/1, SDR1, SPRGs, the RTC, DEC,
 *     its four BATs, the sixteen segment registers;
 *   - where things are: logical addresses through the BATs and the hashed
 *     page table to physical (the table read with data translation off);
 *   - our own exception vectors at physical 0 (MSR[IP] off), then physical
 *     addresses read through a cache-inhibited BAT: memory, the ROMs, the
 *     LC 575's devices -- a machine check (nothing there, TEA) counted and
 *     stepped past. Each address is shown before it's read: if the bus
 *     hangs, the photo says where.
 * Then it stops: restart to leave.
 */
#include "ct.h"

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

/* (-ffixed-r30 -ffixed-r31: the exception stubs' -- where to go back to,
 * and which vector came) */
register u32 resume __asm__("r30");
register u32 fault __asm__("r31");

#define MFSPR(n) ({ u32 v_; __asm__ volatile("mfspr %0,%1" : "=r"(v_) : "i"(n)); v_; })
#define MTSPR(n, v) __asm__ volatile("mtspr %0,%1" : : "i"(n), "r"(v) : "memory")

static struct ct_info *in;
static u8 *scr;
static const u8 *font;
static int cx, cy;

/* ---- the screen ---- */

static void pset(int x, int y, int k)
{
	u8 *row = scr + y * in->row;

	if (x < 0 || y < 0 || x >= (int)in->w || y >= (int)in->h)
		return;
	switch (in->depth) {
	case 16:
		((u16 *)row)[x] = k ? 0 : 0x7FFF;
		break;
	case 32:
		((u32 *)row)[x] = k ? 0 : 0x00FFFFFF;
		break;
	default: {
		int d = in->depth, bit = x * d, sh = 8 - d - (bit & 7);
		u8 m = ((1 << d) - 1) << sh;

		row[bit >> 3] = (row[bit >> 3] & ~m) | (k ? m : 0);
	}
	}
}

static void putch(int c)
{
	int r, b, x0 = CT_TX0 + cx * 8, y0 = CT_TY0 + cy * 16;

	if (c == '\n') {
		cx = 0;
		cy++;
		return;
	}
	for (r = 0; r < 16; r++) {
		u8 g = font[(c & 0xFF) * 16 + r];

		for (b = 0; b < 8; b++)
			pset(x0 + b, y0 + r, g & (0x80 >> b));
		if (y0 + r < (int)in->h) {	/* (out of the cache, whatever the
						 * nanokernel's mapping of it) */
			u8 *p = scr + (y0 + r) * in->row + x0 * (int)in->depth / 8;

			__asm__ volatile("dcbst 0,%0\n\tdcbst 0,%1" : : "r"(p), "r"(p + in->depth - 1) : "memory");
		}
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

static void put2(u32 v)
{
	putch("0123456789ABCDEF"[(v >> 4) & 15]);
	putch("0123456789ABCDEF"[v & 15]);
}

static void stop(void)
{
	for (;;)
		;
}

/* an exception outside a probe: shown, stopped */
void fatal(void)
{
	puts_("\nException ");
	puthex(fault);
	puts_(" at ");
	puthex(MFSPR(273));		/* (the stub's SRR0) */
	stop();
}

/* ---- physical memory, with data translation off a moment ---- */

static u32 msr_now(void)
{
	u32 m;

	__asm__ volatile("mfmsr %0" : "=r"(m));
	return m;
}

static u32 phys_rd(u32 pa)
{
	u32 m = msr_now(), v;

	__asm__ volatile("sync\n\tmtmsr %2\n\tisync\n\tlwz %0,0(%1)\n\tsync\n\tmtmsr %3\n\tisync"
			 : "=&r"(v) : "b"(pa), "r"(m & ~0x10), "r"(m) : "memory");
	return v;
}

static void phys_wr(u32 pa, u32 v)
{
	u32 m = msr_now();

	__asm__ volatile("sync\n\tmtmsr %2\n\tisync\n\tstw %0,0(%1)\n\tdcbst 0,%1\n\tsync\n\t"
			 "icbi 0,%1\n\tmtmsr %3\n\tisync"
			 : : "r"(v), "b"(pa), "r"(m & ~0x10), "r"(m) : "memory");
}

/* ---- the MMU as the nanokernel left it ---- */

static u32 batu[4], batl[4], sdr1;
static int is601;		/* (else a later 60x -- QEMU's G3, ppc/cardtest/qemu: its DBATs) */

static u32 mfsrin(u32 ea)
{
	u32 v;

	__asm__ volatile("mfsrin %0,%1" : "=r"(v) : "r"(ea));
	return v;
}

/* a BAT's reach: 0 if not valid, else the mask of the offset in it (the
 * 601's: valid in its lower word, 8 MB at most; a 60x's: Vs in its upper) */
static u32 bat_mask(int i)
{
	if (is601)
		return batl[i] & 0x40 ? ((batl[i] & 0x3F) << 17) | 0x1FFFF : 0;
	return batu[i] & 2 ? ((batu[i] >> 2 & 0x7FF) << 17) | 0x1FFFF : 0;
}

/* logical to physical: the 601's BATs (unified: no DBATs; 8 MB at most),
 * then the segment and the hashed page table. *how: B, P, T (a direct-store
 * segment: its register returned), - (not mapped) */
static u32 xlate(u32 ea, char *how)
{
	u32 sr, vsid, pi, org, mask;
	int i, h;

	for (i = 0; i < 4; i++) {
		u32 m = bat_mask(i);

		if (m && (((ea ^ batu[i]) & ~m & 0xFFFE0000) == 0)) {
			*how = 'B';
			return (batl[i] & ~m & 0xFFFE0000) | (ea & m);
		}
	}
	sr = mfsrin(ea);
	if (sr & 0x80000000) {
		*how = 'T';
		return sr;
	}
	vsid = sr & 0xFFFFFF;
	pi = (ea >> 12) & 0xFFFF;
	org = sdr1 & 0xFFFF0000;
	mask = sdr1 & 0x1FF;
	for (h = 0; h < 2; h++) {
		u32 hash = ((vsid & 0x7FFFF) ^ pi) & 0x7FFFF;
		u32 pteg, want;

		if (h)
			hash = ~hash & 0x7FFFF;
		pteg = org | (((hash >> 10) & mask) << 16) | ((hash & 0x3FF) << 6);
		want = 0x80000000 | (vsid << 7) | (h << 6) | (pi >> 10);
		for (i = 0; i < 8; i++)
			if (phys_rd(pteg + i * 8) == want) {
				*how = 'P';
				return (phys_rd(pteg + i * 8 + 4) & 0xFFFFF000) | (ea & 0xFFF);
			}
	}
	*how = '-';
	return 0;
}

static void show_xlate(const char *name, u32 ea)
{
	char how;
	u32 pa = xlate(ea, &how);

	puts_(name);
	puthex(ea);
	putch('>');
	putch(how);
	puthex(pa);
	puts_("  ");
}

/* ---- the exception stubs: at each vector, SRR0 kept in SPRG1, the vector
 * in r31, back by rfi to r30 (a probe's resume, else fatal) ---- */

extern const u32 vec_stub[], vec_stub_end[];
__asm__(
	"	.text\n"
	"	.globl vec_stub, vec_stub_end\n"
	"vec_stub:\n"
	"	mfsrr0 31\n"
	"	mtsprg 1,31\n"
	"	li 31,0\n"		/* (patched: the vector) */
	"	mtsrr0 30\n"
	"	rfi\n"
	"vec_stub_end:\n");

static void vectors(void)
{
	static const u16 v[] = { 0x200, 0x300, 0x400, 0x600, 0x700, 0x800, 0xC00 };
	int i, j, n = vec_stub_end - vec_stub;

	for (i = 0; i < (int)(sizeof v / sizeof v[0]); i++)
		for (j = 0; j < n; j++)
			phys_wr(v[i] + j * 4, j == 2 ? (vec_stub[j] & 0xFFFF0000) | v[i] : vec_stub[j]);
	/* (MSR[IP] off: the vectors at 0, not the ROM's 0xFFF00000; ME on -- a
	 * machine check with it off is a checkstop) */
	__asm__ volatile("mtmsr %0\n\tisync" : : "r"((msr_now() & ~0x40) | 0x1000));
}

/* ---- physical reads through a BAT, cache inhibited ---- */

static int pbat = -1;		/* (the BAT used: one the nanokernel hasn't) */
static u32 win;			/* (its logical window, 8 MB) */

static void set_bat(u32 u, u32 l)
{
	switch (pbat + (is601 ? 0 : 4)) {	/* (the 601's IBATs; a 60x's DBATs) */
	case 0: MTSPR(529, 0); MTSPR(528, u); MTSPR(529, l); break;
	case 1: MTSPR(531, 0); MTSPR(530, u); MTSPR(531, l); break;
	case 2: MTSPR(533, 0); MTSPR(532, u); MTSPR(533, l); break;
	case 3: MTSPR(535, 0); MTSPR(534, u); MTSPR(535, l); break;
	case 4: MTSPR(536, 0); MTSPR(537, l); MTSPR(536, u); break;
	case 5: MTSPR(538, 0); MTSPR(539, l); MTSPR(538, u); break;
	case 6: MTSPR(540, 0); MTSPR(541, l); MTSPR(540, u); break;
	case 7: MTSPR(542, 0); MTSPR(543, l); MTSPR(542, u); break;
	}
	__asm__ volatile("isync" : : : "memory");
}

/* pa read, a byte (I/O) or a word; 0 or the vector it faulted by */
static u32 probe(u32 pa, int byte, u32 *val)
{
	u32 a = win | (pa & 0x7FFFFF), v = 0;

	if (is601)	/* (I: 0x20; Ku: 4; PP: 2 read/write. V: 0x40; BSM 0x3F: 8 MB) */
		set_bat(win | 0x20 | 0x4 | 0x2, (pa & 0xFF800000) | 0x40 | 0x3F);
	else		/* (BL 0x3F: 8 MB; Vs. I and G; PP 2) */
		set_bat(win | 0x3F << 2 | 2, (pa & 0xFF800000) | 0x20 | 0x08 | 0x2);
#ifdef CT_FAULTTEST	/* (qemu/run.sh FAULT=1: the first probe through no BAT -- a
			 * DSI, to see the stubs bring it back) */
	if (pa == 0)
		set_bat(0, 0);
#endif
	fault = 0;
	if (byte)
		__asm__ volatile("lis 30,1f@ha\n\taddi 30,30,1f@l\n\tsync\n\t"
				 "lbz %0,0(%1)\n\tsync\n\tisync\n1:" : "=&r"(v) : "b"(a) : "memory");
	else
		__asm__ volatile("lis 30,1f@ha\n\taddi 30,30,1f@l\n\tsync\n\t"
				 "lwz %0,0(%1)\n\tsync\n\tisync\n1:" : "=&r"(v) : "b"(a) : "memory");
	resume = (u32)fatal;
	set_bat(0, 0);
	*val = v;
	return fault;
}

static const struct { u32 pa; int byte; } probes[] = {
	{ 0x00000000, 0 },	/* RAM */
	{ 0xFFC00000, 0 },	/* a Power Mac ROM's start (4 MB at the top) */
	{ 0xFFF00100, 0 },	/* the 601's reset vector */
	{ 0x40800000, 0 },	/* the LC 575's 68k ROM */
	{ 0xF9000000, 0 },	/* DAFB's VRAM */
	{ 0x5FFFFFFC, 0 },	/* the 040 Macs' CPU ID register */
	{ 0x50F01C00, 1 },	/* VIA1's IER */
	{ 0x50F14800, 1 },	/* the EASC's version */
	{ 0x50F00000, 1 },	/* VIA1's port B (Cuda) */
};

/* ---- in ---- */

void ct_main(struct ct_info *i)
{
	u32 pvr, msr, tl, tu;
	int k, col;

	in = i;
	scr = (u8 *)i->scr;
	font = (const u8 *)i->font;
	cx = 0;
	cy = i->cy;
	resume = (u32)fatal;
	fault = 0;

	pvr = MFSPR(287);
	msr = msr_now();
	sdr1 = MFSPR(25);
	puts_("Native! PVR ");
	puthex(pvr);
	puts_(" MSR ");
	puthex(msr);
	puts_(" HID0 ");
	puthex(MFSPR(1008));
	puts_("\nHID1 ");
	puthex(MFSPR(1009));
	puts_(" SDR1 ");
	puthex(sdr1);
	puts_(" DEC ");
	puthex(MFSPR(22));
	is601 = (pvr >> 16) == 1;
	puts_("\nRTC ");
	if (is601) {
		tu = MFSPR(4);
		tl = MFSPR(5);
		puthex(tu);
		putch('.');
		puthex(tl);
	} else
		puts_("(no 601)");
	puts_(" r1 ");
	{
		u32 sp;

		__asm__ volatile("mr %0,1" : "=r"(sp));
		puthex(sp);
	}
	puts_("\nSPRG ");
	puthex(MFSPR(272));
	putch(' ');
	puthex(MFSPR(273));
	putch(' ');
	puthex(MFSPR(274));
	putch(' ');
	puthex(MFSPR(275));
	{
		if (is601) {
			batu[0] = MFSPR(528); batl[0] = MFSPR(529);
			batu[1] = MFSPR(530); batl[1] = MFSPR(531);
			batu[2] = MFSPR(532); batl[2] = MFSPR(533);
			batu[3] = MFSPR(534); batl[3] = MFSPR(535);
		} else {
			batu[0] = MFSPR(536); batl[0] = MFSPR(537);
			batu[1] = MFSPR(538); batl[1] = MFSPR(539);
			batu[2] = MFSPR(540); batl[2] = MFSPR(541);
			batu[3] = MFSPR(542); batl[3] = MFSPR(543);
		}
		for (k = 0; k < 4; k++) {
			puts_(k & 1 ? " BAT" : "\nBAT");
			putch('0' + k);
			putch(' ');
			puthex(batu[k]);
			putch(' ');
			puthex(batl[k]);
			if (pbat < 0 && !bat_mask(k))
				pbat = k;
		}
	}
	for (k = 0; k < 16; k++) {
		if (k % 6 == 0) {
			puts_("\nSR");
			putch("0123456789ABCDEF"[k]);
			putch(' ');
		} else
			putch(' ');
		puthex(mfsrin(k << 28));
	}
	putch('\n');
	col = 0;
	{
		static const char *nm[] = { "code ", "info ", "scr ", "low ", "ROM ", "top " };
		u32 ea[6];

		ea[0] = CT_ADDR;
		ea[1] = (u32)i;
		ea[2] = i->scr;
		ea[3] = 0;
		ea[4] = i->rombase;
		ea[5] = i->memtop - 4;
		for (k = 0; k < 6; k++) {
			show_xlate(nm[k], ea[k]);
			if (++col == 2) {
				putch('\n');
				col = 0;
			}
		}
	}
	puts_("Vectors at 0: ");
	vectors();
	puts_("ok. MSR ");
	puthex(msr_now());
	{			/* (the window: a segment not direct-store and none of
				 * ours -- the screen, the code and stack, the 68k's) */
		static const u32 cand[] = { 0xD, 0xC, 0xE, 0xB, 0xA, 0x9 };
		u32 used = (1 << (i->scr >> 28)) | (1 << (CT_ADDR >> 28)) |
			   (1 << ((u32)i >> 28)) | (1 << (i->font >> 28)) | 1;

		for (k = 0; k < (int)(sizeof cand / sizeof cand[0]); k++)
			if (!(used & (1 << cand[k])) && !(mfsrin(cand[k] << 28) & 0x80000000)) {
				win = cand[k] << 28;
				break;
			}
	}
	if (pbat < 0 || !win) {
		puts_("\nNo free BAT or window for the probes.");
		stop();
	}
	puts_(" BAT");
	putch('0' + pbat);
	putch(' ');
	puthex(win);
	col = 0;
	for (k = 0; k < (int)(sizeof probes / sizeof probes[0]); k++) {
		u32 v, f;

		puts_(col ? "  " : "\n");
		puthex(probes[k].pa);
		putch('=');
		f = probe(probes[k].pa, probes[k].byte, &v);
		if (f) {
			puts_(f == 0x200 ? "MC" : "ex");
			if (f != 0x200)
				put2(f >> 4);
			puts_(probes[k].byte ? "" : "------");
		} else if (probes[k].byte)
			put2(v);
		else
			puthex(v);
		if (++col == 3)
			col = 0;
	}
	puts_("\nDone: restart to leave.");
	stop();
}

/* the entry: our bss cleared (the stack in it), r3 kept, then ct_main */
__asm__(
	"	.section .text.start,\"ax\"\n"
	"	.globl _start\n"
	"_start:\n"
	"	lis 5,__bss_start@ha\n"
	"	addi 5,5,__bss_start@l\n"
	"	lis 6,_end@ha\n"
	"	addi 6,6,_end@l\n"
	"	li 0,0\n"
	"1:	cmplw 5,6\n"
	"	bge 2f\n"
	"	stw 0,0(5)\n"
	"	addi 5,5,4\n"
	"	b 1b\n"
	"2:	lis 1,ct_stack_top@ha\n"
	"	addi 1,1,ct_stack_top@l\n"
	"	stwu 0,-16(1)\n"
	"	b ct_main\n"
	"	.text\n");

u8 ct_stack[16384] __attribute__((aligned(16)));
__asm__(".globl ct_stack_top\n\t.set ct_stack_top, ct_stack + 16384");
