// SPDX-License-Identifier: GPL-2.0
/*
 * The Amiga loader, stage 2.
 *
 * Called with exec still running, by the boot block (boot.S: a floppy) or
 * by the AmigaDOS command (amiget.S: a file on any disk). It reads two gzip
 * streams, the kernel and its root's ROMfs, and unpacks them into the fast
 * RAM as they come, then takes over the machine: interrupts off, the kernel
 * moved to KERNEL_ADDR and the root to the trapdoor's RAM (where exec's own
 * data was till then), and the jump.
 */
#include "layout.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

/* ---- what lib/decompress_inflate.c needs in pre-boot mode ---- */
#define STATIC static
#define PREBOOT
#define INIT
#include <linux/types.h>
#include <linux/stddef.h>
static unsigned long free_mem_ptr, free_mem_end_ptr;	/* (stage2_main's) */
#include "../../src/linux/lib/decompress_inflate.c"
#include <asm/a500.h>

void *memcpy(void *d, const void *s, unsigned long n)
{
	u8 *dp = d;
	const u8 *sp = s;

	if (!(((unsigned long)dp | (unsigned long)sp) & 1)) {
		u32 *dl = (u32 *)dp;
		const u32 *sl = (const u32 *)sp;

		for (; n >= 16; n -= 16) {
			*dl++ = *sl++; *dl++ = *sl++;
			*dl++ = *sl++; *dl++ = *sl++;
		}
		dp = (u8 *)dl;
		sp = (const u8 *)sl;
	}
	while (n--)
		*dp++ = *sp++;
	return d;
}

void *memset(void *d, int c, unsigned long n)
{
	u8 *dp = d;

	while (n--)
		*dp++ = c;
	return d;
}

/*
 * The entry, then what mkadf.py fills in (by its magic): where the streams
 * are, in bytes from the disk's (or the file's) start.
 */
__asm__(".section .entry,\"ax\"\n"
	"	lea	_data_end,%a0\n"		/* (the bss zeroed) */
	"1:	clr.w	(%a0)+\n"
	"	cmp.l	#_end,%a0\n"
	"	bcs.s	1b\n"
	"	move.l	%a2,-(%sp)\n"		/* amiget.S's reader, or 0 */
	"	move.l	%a1,-(%sp)\n"		/* trackdisk's request */
	"	jsr	stage2_main\n"
	".text\n");

static volatile struct {
	char magic[8];
	u32 kernel_off, kernel_len;	/* (compressed) */
	u32 kernel_mem;			/* ...its room in RAM, its bss too */
	u32 root_off, root_len, root_size;
	char cmdline[128];
} info __attribute__((section(".data"))) = { .magic = "NugInfo" };

/* ---- exec ---- */
#define EXEC	(*(u8 **)4)

static u32 exec_call(int lvo, u32 d0, u32 d1, void *a1)
{
	register u32 r0 __asm__("d0") = d0;
	register u32 r1 __asm__("d1") = d1;
	register void *ra1 __asm__("a1") = a1;
	register u8 *a0 __asm__("a0") = EXEC + lvo;

	__asm__ volatile ("move.l %%a6,-(%%sp)\n\tmove.l 4.w,%%a6\n\tjsr (%%a0)\n\tmove.l (%%sp)+,%%a6"
			  : "+d" (r0), "+d" (r1), "+a" (ra1), "+a" (a0) : : "memory", "cc");
	return r0;
}
#define AllocAbs(n, p)	exec_call(-204, n, 0, p)
#define DoIO(io)	((signed char)exec_call(-456, 0, 0, io))

struct ioreq {			/* (struct IOExtTD's start) */
	u8 head[28];
	u16 cmd;
	u8 flags, error;
	u32 actual, length;
	void *data;
	u32 offset;
	u32 count, label;		/* (trackdisk's own) */
} __attribute__((packed, aligned(2)));

static struct ioreq *td;
typedef int (*reader)(u8 *to, u32 off, u32 len);	/* (amiget.S's: 0 if all came) */
static reader file_read;

/* ---- the screen: 640 x 200, drawn by hand ---- */
#define ROW		80
#define BAR_Y		120
#define BAR_H		8
#define BAR_X0		20
#define BAR_X1		60
#define MSG_Y		136

#include "../../floppy/icon.h"
#include "../../src/linux/lib/fonts/font_6x11.c"

static u8 *const scr = (u8 *)S2_SCREEN;

static void screen_on(void)
{
	u16 *c = (u16 *)S2_COPPER;
	int i;

	memset(scr, 0, ROW * 200);
	for (i = 0; i < 8; i++) {	/* (sprites: an empty one) */
		*c++ = R_SPR0PT + 4 * i, *c++ = S2_COPPER >> 16;
		*c++ = R_SPR0PT + 4 * i + 2, *c++ = (S2_COPPER & 0xffff) + 0x200;
	}
	*(u32 *)(S2_COPPER + 0x200) = 0;
#define COP(r, v)	(*c++ = (r), *c++ = (v))
	COP(R_BPLCON0, 0x9200);
	COP(R_BPLCON1, 0);
	COP(R_BPLCON2, 0x24);
	COP(R_BPL1MOD, 0);
	COP(R_DIWSTRT, 0x4481);		/* (200 rows, in PAL's middle; NTSC's too) */
	COP(R_DIWSTOP, 0x0cc1);
	COP(R_DDFSTRT, 0x3c);
	COP(R_DDFSTOP, 0xd4);
	COP(R_COLOR(0), 0x0ccc);
	COP(R_COLOR(1), 0x0112);
	COP(R_BPL1PT, S2_SCREEN >> 16);
	COP(R_BPL1PT + 2, S2_SCREEN & 0xffff);
	*c++ = 0xffff, *c++ = 0xfffe;
	CUSTOM_L(R_COP1LC) = S2_COPPER;
	CUSTOM(R_COPJMP1) = 0;
	CUSTOM(R_DMACON) = SETCLR | DMA_MASTER | DMA_COPPER | DMA_BITPLANE;
}

static void text(int y, const char *s)
{
	int n = 0, x, r;

	while (s[n])
		n++;
	memset(scr + y * ROW, 0, 11 * ROW);
	for (x = (ROW - n) / 2; *s; s++, x++)
		for (r = 0; r < 11; r++)
			scr[(y + r) * ROW + x] = ((const u8 *)font_vga_6x11.data)[11 * (u8)*s + r] >> 1;
}

static int lace;		/* the left mouse button, held while it loads */

static void bar(u32 num, u32 den)
{
	int n = (num >> 8) * (BAR_X1 - BAR_X0) / ((den >> 8) + 1), y;

	for (y = BAR_Y; y < BAR_Y + BAR_H; y++) {
		memset(scr + y * ROW + BAR_X0, 0xff, n);
		memset(scr + y * ROW + BAR_X0 + n, 0, BAR_X1 - BAR_X0 - n);
	}
	if (!lace && !(*(volatile u8 *)0xBFE001 & 0x40)) {
		lace = 1;
		text(MSG_Y, "Loading, for an interlaced screen");
	}
}

static void frame(void)
{
	int y, i;

	(void)icon_mask;
	for (y = 0; y < 32; y++)	/* (each pixel two across: they're tall) */
		for (i = 0; i < 32; i++)
			if (icon_data[y] & (0x80000000u >> i))
				scr[(50 + y) * ROW + 36 + i / 4] |= 0xc0 >> (2 * (i & 3));
	memset(scr + (BAR_Y - 2) * ROW + BAR_X0, 0xff, BAR_X1 - BAR_X0);
	memset(scr + (BAR_Y + BAR_H + 1) * ROW + BAR_X0, 0xff, BAR_X1 - BAR_X0);
	for (y = BAR_Y - 2; y < BAR_Y + BAR_H + 2; y++) {
		scr[y * ROW + BAR_X0 - 1] = 3;
		scr[y * ROW + BAR_X1] = 0xc0;
	}
}

static void stop(const char *why)
{
	text(MSG_Y, why);
	for (;;)
		;
}

static void unpack_error(char *x)
{
	stop(x);
}

/* ---- memory ---- */
struct memhdr {
	struct memhdr *next, *prev;
	u8 type, pri;
	char *name;
	u16 attr;
	void *first;
	u32 lo, hi, free;
} __attribute__((packed, aligned(2)));

static struct a500_boot boot;

static void find_memory(void)
{
	struct memhdr *m;

	for (m = *(struct memhdr **)(EXEC + 322); m->next; m = m->next) {
		u32 lo = m->lo & ~0xffffu;	/* (exec's header, its base, at the start) */

		if (m->attr & 2)
			boot.chip_end = m->hi;
		else if (lo <= KERNEL_ADDR && m->hi > KERNEL_ADDR) {
			boot.fast_start = lo;
			boot.fast_end = m->hi;
		} else if (lo == 0xC00000) {
			boot.slow_start = lo;
			boot.slow_end = m->hi;
		}
	}
}

/* ---- reading ---- */
/*
 * The drive reads ahead while we unpack: NBUF requests queued with
 * trackdisk.device (a task of its own), a track each, in a ring. The two
 * streams follow each other on the disk, so it's all one run of bytes.
 */
#define NBUF	8
static struct ioreq ios[NBUF];	/* (IOExtTDs: 1.3's are 56 bytes) */
static u8 *bufs;
static u32 next_base, end_off;		/* the next track to ask for; where the data ends */
static u32 at, have;			/* in the current buffer: where, how much is left */
static int cur = -1;
static u32 pos, done, total, left;

static void ask(int i)
{
	u32 n = end_off - next_base;

	if (next_base >= end_off)
		return;
	ios[i].cmd = 2;
	ios[i].length = n < TRACK_BYTES ? (n + 511) & ~511u : TRACK_BYTES;
	ios[i].data = bufs + i * TRACK_BYTES;
	ios[i].offset = next_base;
	next_base += TRACK_BYTES;
	exec_call(-462, 0, 0, &ios[i]);	/* SendIO */
}

static void read_start(u32 off, u32 len)
{
	int i;

	pos = off;
	total = len;
	end_off = off + len;
	if (file_read)
		return;
	bufs = (u8 *)exec_call(-198, NBUF * TRACK_BYTES, 2, NULL);	/* AllocMem, chip */
	if (!bufs)
		stop("There isn't enough chip memory free.");
	next_base = off - off % TRACK_BYTES;
	have = 0;
	at = off % TRACK_BYTES;
	for (i = 0; i < NBUF; i++) {
		memcpy(&ios[i], td, sizeof(ios[i]));
		ask(i);
	}
}

/* the unpacker's: up to n more bytes of its stream */
static long fill(void *to, unsigned long n)
{
	u8 *d = to;
	u32 got = 0;

	if (n > left)
		n = left;
	while (got < n) {
		u32 k = n - got;

		if (file_read) {
			if (k > TRACK_BYTES)
				k = TRACK_BYTES;
			if (file_read((u8 *)TRACK_ADDR, pos, k))
				stop("The file can't be read.");
			memcpy(d + got, (u8 *)TRACK_ADDR, k);
		} else {
			if (!have) {
				if (cur >= 0)
					ask(cur);
				cur = (cur + 1) % NBUF;
				if ((signed char)exec_call(-474, 0, 0, &ios[cur]))	/* WaitIO */
					stop("The disk can't be read.");
				have = TRACK_BYTES - at;
			}
			if (k > have)
				k = have;
			memcpy(d + got, bufs + cur * TRACK_BYTES + at, k);
			have -= k;
			at = have ? at + k : 0;
		}
		got += k;
		pos += k;
		done += k;
	}
	left -= got;
	bar(done, total);
	return got;
}

/* (through a window: without one, zlib wants all its input at once) */
static u8 *out;

static long flush(void *p, unsigned long n)
{
	memcpy(out, p, n);
	out += n;
	return n;
}

static void unpack(u32 len, u32 to, const char *failed)
{
	left = len;
	if (file_read && info.root_len == info.root_size) {
		/* (a hard disk's: not packed, straight to its place -- the
		 * unpacking is most of a minute, the disk a few seconds) */
		while (left) {
			u32 k = left < 0x8000 ? left : 0x8000;

			if (file_read((u8 *)to, pos, k))
				stop("The file can't be read.");
			to += k, pos += k, done += k, left -= k;
			bar(done, total);
		}
		return;
	}
	out = (u8 *)to;
	malloc_ptr = 0;
	malloc_count = 0;
	if (__decompress(NULL, 0, fill, flush, NULL, 0, NULL, unpack_error))
		stop(failed);
	while (left) {			/* (gzip's last bytes, if it didn't ask for them) */
		static u8 junk[16];

		fill(junk, 16);
	}
}

/* ---- the machine ours ---- */

/* n bytes down to a lower (or other) place: 48 at a time */
static void move(u32 to, u32 from, u32 n)
{
	u32 count = n / 48 + 1;		/* (a call of libgcc's: before the registers are set) */
	register u32 a0 __asm__("a0") = from;
	register u32 a1 __asm__("a1") = to;
	register u32 d0 __asm__("d0") = count;

	__asm__ volatile ("movem.l %%d2-%%d7/%%a2-%%a6,-(%%sp)\n"
			  "1:	movem.l (%%a0)+,%%d1-%%d7/%%a2-%%a6\n"
			  "	movem.l %%d1-%%d7/%%a2-%%a6,(%%a1)\n"
			  "	lea	48(%%a1),%%a1\n"
			  "	subq.l	#1,%%d0\n"
			  "	bne.s	1b\n"
			  "	movem.l (%%sp)+,%%d2-%%d7/%%a2-%%a6"
			  : "+a" (a0), "+a" (a1), "+d" (d0) : : "d1", "memory", "cc");
}

/*
 * The ROM's graphics.library stays usable (userland/amiga-rom.h): its base
 * and exec's, both in RAM that's Linux's from now on, copied to where it
 * isn't, and ExecBase pointed at the copy.
 */
static void keep_libs(void)
{
	u8 *exec = EXEC, *l, *to = (u8 *)A500_ROMLIBS_ADDR + 8;
	u8 *const libs[2] = { exec, NULL };
	u8 *gfx = NULL, *at[2];
	int i;

	for (l = *(u8 **)(exec + 378); *(u8 **)l; l = *(u8 **)l) {	/* LibList */
		const char *n = *(const char **)(l + 10), *g = "graphics.library";

		while (*n && *n == *g)
			n++, g++;
		if (!*n && !*g)
			gfx = l;
	}
	if (!gfx || *(u16 *)(gfx + 20) != 34)	/* (1.3's only: with 2.05's, the desktop
						 * crashed; it draws by itself then) */
		return;
	for (i = 0; i < 2; i++) {
		u8 *b = i ? gfx : libs[0];
		u32 neg = *(u16 *)(b + 16), size = *(u16 *)(b + 18);

		if (to + neg + size > (u8 *)A500_BAND_ADDR)
			return;
		memcpy(to, b - neg, neg + size);
		at[i] = to + neg;
		to += (neg + size + 3) & ~3u;
	}
	*(u8 **)(A500_ROMLIBS_ADDR + 4) = at[1];
	*(u32 *)A500_ROMLIBS_ADDR = A500_ROMLIBS_MAGIC;
	EXEC = at[0];
}

static u32 ktmp, rtmp;			/* unpacked here, till the machine's ours */

#include "keep.c"

static void __attribute__((noreturn, used)) take_over(void)
{
	u32 root;
	int i;

	/* (from the gate too: the stack's still exec's) */
	keep_libs();
	/* (the root's first: the kernel's place may reach into it) */
	if (boot.gate)			/* (the trapdoor's is exec's, in part: it stays) */
		root = rtmp;
	else if (boot.slow_end - boot.slow_start >= info.root_size) {
		root = boot.slow_start;		/* (exec's own data was there) */
		move(root, rtmp, info.root_size);
		if (ktmp != KERNEL_ADDR)
			move(KERNEL_ADDR, ktmp, rtmp - ktmp);
	} else {		/* (no trapdoor RAM: after the kernel) */
		root = (KERNEL_ADDR + info.kernel_mem + 4095) & ~4095u;
		if (root > rtmp)
			stop("There isn't enough memory for the system.");
		if (ktmp != KERNEL_ADDR)
			move(KERNEL_ADDR, ktmp, rtmp - ktmp);
		move(root, rtmp, info.root_size);
	}
	boot.romfs = root;
	boot.romfs_size = info.root_size;
	boot.magic = A500_BOOT_MAGIC;
	for (i = 0; i < (int)sizeof(info.cmdline); i++)
		boot.cmdline[i] = info.cmdline[i];
	for (i = 0; boot.cmdline[i]; i++)
		;
	if (lace && i + 11 < (int)sizeof(boot.cmdline))
		memcpy(boot.cmdline + i, " a500.lace", 11);
	*(struct a500_boot *)A500_BOOT_ADDR = boot;
	text(MSG_Y, "Starting Linux");
	((void (*)(void))KERNEL_ADDR)();
	for (;;)
		;
}

static int option(const char *o)	/* (is it on the command line?) */
{
	int i, k;

	for (i = 0; info.cmdline[i]; i++) {
		for (k = 0; o[k] && info.cmdline[i + k] == o[k]; k++)
			;
		if (!o[k])
			return 1;
	}
	return 0;
}

static void __attribute__((noreturn, used)) from_gate(void)
{
	CUSTOM(R_INTREQ) = 0x7fff;
	CUSTOM(R_DMACON) = DMA_DISK | DMA_SPRITE | DMA_BLITTER | 0xf;
	__asm__ volatile ("move.l %0,%%sp\n\tjmp take_over" : : "i" (STACK_TOP));
	__builtin_unreachable();
}

void stage2_main(struct ioreq *io, reader r)
{
	int chip, fast;

	td = io;
	file_read = r;
	screen_on();
	frame();
	text(MSG_Y, "Loading");
	find_memory();
	if (!boot.fast_end || boot.fast_end - KERNEL_ADDR < 0x180000)
		stop("This needs 2 MB of fast RAM at $200000 (an A590's, say).");

	/*
	 * Unpacked with exec still running (it has the drive): so not to
	 * where they go yet, which is exec's (its list of the fast RAM is at
	 * the RAM's start), but a little above, and the root at the end.
	 */
	rtmp = (boot.fast_end - info.root_size - 64) & ~4095u;
	ktmp = (rtmp - info.kernel_mem) & ~4095u;
	chip = !!AllocAbs(A500_CHIP_KEEP, (void *)A500_CHIP_BASE);
	fast = !!AllocAbs(boot.fast_end - KERNEL_ADDR, (void *)KERNEL_ADDR);
	if (fast)			/* (nothing of exec's there: at once to its place) */
		ktmp = KERNEL_ADDR;
	if (rtmp < KERNEL_ADDR + 0x1000 + info.kernel_mem ||
	    (!fast && !AllocAbs(boot.fast_end - ktmp, (void *)ktmp)))
		stop("There isn't enough memory free.");
	free_mem_ptr = exec_call(-198, HEAP_BYTES, 0, NULL);
	if (!free_mem_ptr)
		stop("There isn't enough memory free.");
	free_mem_end_ptr = free_mem_ptr + HEAP_BYTES;
	read_start(info.kernel_off, info.kernel_len + info.root_len);
	unpack(info.kernel_len, ktmp, "The kernel can't be unpacked.");
	unpack(info.root_len, rtmp, "The system can't be unpacked.");

	if (!file_read) {		/* (the motor off) */
		ios[0].cmd = 9;
		ios[0].length = 0;
		DoIO(&ios[0]);
		FreeMem(bufs, NBUF * TRACK_BYTES);
	}
	FreeMem((void *)(free_mem_end_ptr - HEAP_BYTES), HEAP_BYTES);
	if (chip && fast) {
		if (!option("a500.norom") && keep_exec()) {
			text(MSG_Y, "Starting Linux");
			through_gate(from_gate);
		}
	}
	exec_call(-120, 0, 0, NULL);	/* Disable */
	exec_call(-150, 0, 0, NULL);	/* SuperState */
	CUSTOM(R_INTENA) = 0x7fff;
	CUSTOM(R_INTREQ) = 0x7fff;
	CUSTOM(R_DMACON) = DMA_DISK | DMA_SPRITE | DMA_BLITTER | 0xf;
	__asm__ volatile ("move.w #0x2700,%%sr\n\tmove.l %0,%%sp\n\tjmp take_over"
			  : : "i" (STACK_TOP));
	__builtin_unreachable();
}
