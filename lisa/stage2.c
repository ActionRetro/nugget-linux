// SPDX-License-Identifier: GPL-2.0
/*
 * Lisa loader, stage 2.
 *
 * Loaded by the boot block to STAGE2_ADDR. Reads the compressed image from
 * the floppy (after itself) through the I/O board's floppy controller, or
 * from the ProFile if that's what the boot block came from (S2_DRIVE),
 * drawing a progress bar, so that it ends at HEAP_ADDR: what's on disk 1,
 * then (if it didn't fit) the rest from disk 2, asked for once disk 1 is
 * ejected. Then it decompresses it to KERNEL_ADDR with the kernel's own
 * zlib, and jumps.
 *
 * The image is gzip streams one after another (the kernel, then its ROMfs),
 * followed by their total size (4 bytes, big endian), as on the Plus; or,
 * on the ProFile (S2_RAW), the kernel and its ROMfs as they are.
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
static unsigned long free_mem_ptr = HEAP_ADDR;
static unsigned long free_mem_end_ptr = HEAP_END;
#include "../src/linux/lib/decompress_inflate.c"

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

/* ---- the header, then the entry (boot.S jumps to STAGE2_ADDR + S2_ENTRY) ---- */
void stage2_main(void);

__attribute__((section(".header"), used))
static const u8 header[S2_ENTRY] = "NuggetLisaBoot";	/* the rest filled in */

/* interrupts off, our own stack, then C */
#define STR_(x)	#x
#define STR(x)	STR_(x)
__asm__(".section .entry,\"ax\"\n"
	"	move.w	#0x2700, %sr\n"
	"	move.l	#" STR(STACK_TOP) ", %sp\n"
	"	jsr	catch_init\n"
	"	jmp	stage2_main\n"
	".text\n");

/*
 * Every exception (vectors 2-63) to a stub that pushes its number, then
 * exc_report: whatever booted us (the boot ROM, or the ProFile Selector,
 * which loads block 0 itself) may have left handlers that restart the
 * machine, and a fault here should say so and stop instead.
 */
void exc_report(u16 *f) __attribute__((noreturn, used));
__asm__(".text\n"
	"exc_stubs:\n"
	"	.set	n, 2\n"
	"	.rept	62\n"
	"	move.w	#n, -(%sp)\n"
	"	bra.w	exc_common\n"
	"	.set	n, n + 1\n"
	"	.endr\n"
	"exc_common:\n"
	"	move.w	#0x2700, %sr\n"
	"	move.l	%sp, -(%sp)\n"
	"	jsr	exc_report\n");

void catch_init(void) __attribute__((used));
void catch_init(void)
{
	extern const u8 exc_stubs[];
	volatile u32 *vec;
	int n;

	__asm__("" : "=a"(vec) : "0"(0));	/* (the vectors, at 0) */
	for (n = 2; n < 64; n++)
		vec[n] = (u32)exc_stubs + 8 * (n - 2);
	*(volatile u8 *)0xFCE800 = SCREEN >> 15;	/* the screen: ours */
}

static u32 hdr32(int off)
{
	const volatile u8 *h = (const volatile u8 *)STAGE2_ADDR + off;

	return (u32)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3];
}

/* ---- the screen ---- */
#define ROWBYTES	90
#define SCREEN_P	((volatile u8 *)SCREEN)
#define BAR_Y		234	/* (the kernel goes on with it: lisa/early.c's, the same) */
#define BAR_H		10
#define BAR_X0		15	/* in bytes: pixels 120..599 */
#define BAR_X1		75

static void hline_bytes(int y, int x0, int x1, u8 v)
{
	volatile u8 *p = SCREEN_P + y * ROWBYTES;
	int x;

	for (x = x0; x < x1; x++)
		p[x] = v;
}

static void clear_screen(void)
{
	int y;

	for (y = 0; y < 364; y++)
		hline_bytes(y, 0, ROWBYTES, 0);
}

static void bar_frame(void)
{
	int y;

	hline_bytes(BAR_Y - 2, BAR_X0 - 1, BAR_X1 + 1, 0xff);
	hline_bytes(BAR_Y + BAR_H + 1, BAR_X0 - 1, BAR_X1 + 1, 0xff);
	for (y = BAR_Y - 1; y <= BAR_Y + BAR_H; y++) {
		SCREEN_P[y * ROWBYTES + BAR_X0 - 1] = 0x01;
		SCREEN_P[y * ROWBYTES + BAR_X1] = 0x80;
	}
}

static void bar_fill(u32 num, u32 den, u8 pattern)
{
	int width = BAR_X1 - BAR_X0;
	int n = den ? (int)((num / 16) * width / (den / 16 ? den / 16 : 1)) : width;
	int y;

	if (n > width)
		n = width;
	for (y = BAR_Y; y < BAR_Y + BAR_H; y++)
		hline_bytes(y, BAR_X0, BAR_X0 + n, (y & 1) ? pattern : 0xff);
}

/*
 * Text in the kernel's 6x11 font, doubled across (the Lisa's pixels are
 * taller than they're wide), each in 16 pixels: as the kernel's own lines
 * go on after (arch/m68k/68000/lisa/early.c, lisa_boot_status).
 */
#include "../src/linux/lib/fonts/font_6x11.c"

static u16 doubled(u8 b)
{
	u16 r = 0;
	int i;

	for (i = 0; i < 8; i++)
		if (b & (0x80 >> i))
			r |= 0xC000 >> (2 * i);
	return r;
}

static void text_at(int y, const char *s)
{
	int len = 0, x, i, r;

	while (s[len])
		len++;
	for (r = y - 2; r < y + 13; r++)
		hline_bytes(r, 0, ROWBYTES, 0);
	x = (ROWBYTES - 2 * len) / 2;
	for (i = 0; i < len; i++, x += 2) {
		const u8 *g = (const u8 *)font_vga_6x11.data + 11 * (u8)s[i];

		for (r = 0; r < 11; r++) {
			u16 w = doubled(g[r]) >> 2;	/* (12 of 16: centered) */
			volatile u8 *p = SCREEN_P + (y + r) * ROWBYTES + x;

			p[0] = w >> 8;
			p[1] = w;
		}
	}
}

#define MSG_Y	258

/*
 * The penguin from the Plus's loader (floppy/icon.h, over the Happy Mac
 * there), above the name: doubled across and 32 rows stretched to 44, so
 * it looks square on the Lisa's tall pixels. The screen is clear, so its
 * mask isn't needed.
 */
#include "../floppy/icon.h"
#define PENGUIN_Y	98
#define PENGUIN_H	44

static void draw_penguin(void)
{
	int r;

	(void)icon_mask;
	for (r = 0; r < PENGUIN_H; r++) {
		u32 d = icon_data[r * 32 / PENGUIN_H];
		volatile u8 *p = SCREEN_P + (PENGUIN_Y + r) * ROWBYTES + (ROWBYTES - 8) / 2;
		int i;

		for (i = 0; i < 4; i++) {
			u16 w = doubled(d >> (24 - 8 * i));

			p[2 * i] = w >> 8;
			p[2 * i + 1] = w;
		}
	}
}

static void __attribute__((noreturn)) fail(const char *s)
{
	text_at(MSG_Y, s);
	for (;;)
		;
}

static char *hex(char *p, u32 v, int digits)
{
	while (digits--)
		*p++ = "0123456789ABCDEF"[(v >> (4 * digits)) & 15];
	return p;
}

/* f: the vector number, then the 68000's frame (a bus or address error's
 * has 4 words more, first: function code, address, instruction) */
void exc_report(u16 *f)
{
	static char buf[48];
	u16 n = f[0], *fr = f + 1;
	char *p = buf;
	const char *w = "EXCEPTION ";

	while (*w)
		*p++ = *w++;
	p = hex(p, n, 2);
	*p++ = ' ';
	if (n == 2 || n == 3) {
		p = hex(p, (u32)fr[1] << 16 | fr[2], 6);	/* the address */
		*p++ = ' ';
		fr += 4;
	}
	*p++ = 'P'; *p++ = 'C'; *p++ = ' ';
	p = hex(p, (u32)fr[1] << 16 | fr[2], 6);
	*p = 0;
	fail(buf);
}

static void unpack_error(const char *x)
{
	static char buf[40];
	int i;

	for (i = 0; x[i] && i < 39; i++)
		buf[i] = (x[i] >= 'a' && x[i] <= 'z') ? x[i] - 32 : x[i];
	buf[i] = 0;
	fail(buf);
}

/* ---- the floppy controller (see boot.S) ---- */
#define FDC(o)	(((volatile u8 *)FDC_BASE)[o])

/* logical sector -> track and sector (the Sony 400K zones) */
static void place(u32 l, u8 *track, u8 *sector)
{
	u32 t = 0, n = 12;

	while (l >= 16 * n) {
		l -= 16 * n;
		t += 16;
		n--;
	}
	*track = t + l / n;
	*sector = l % n;
}

#include "pf.h"

static int read_sector(u8 drive, u32 l, u8 *dst)
{
	u8 track, sector, err;
	u32 i;

	if (drive == S2_DEV_PROFILE)
		return pf_read(l, 0, dst);
	place(l, &track, &sector);
	FDC(4) = drive;
	FDC(6) = 0;
	FDC(8) = sector;
	FDC(10) = track;
	FDC(12) = 0;
	FDC(2) = 0;			/* read */
	FDC(0) = 0x81;
	for (i = 0x200000; !(*(volatile u8 *)FDC_VIA_IRQ & 0x10); i--)
		if (!i)
			return -1;
	err = FDC(16);
	FDC(2) = 0xcc;
	FDC(0) = 0x85;			/* clear the interrupt */
	for (i = 0x200000; FDC(0) && i; i--)
		;
	if (err)
		return err;
	for (i = 0; i < 512; i++)
		dst[i] = FDC(1024 + 2 * i);
	return 0;
}

/* the disk out of the drive (function 2): it can't be ejected by hand */
static void eject(u8 drive)
{
	u32 i;

	FDC(4) = drive;
	FDC(2) = 2;
	FDC(0) = 0x81;
	for (i = 0x400000; !(*(volatile u8 *)FDC_VIA_IRQ & 0x10) && i; i--)
		;
	FDC(2) = 0xff;
	FDC(0) = 0x85;			/* clear the interrupt */
	for (i = 0x200000; FDC(0) && i; i--)
		;
}

static u32 be32(const u8 *p)
{
	return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static int same(const u8 *a, const char *b, int n)
{
	while (n--)
		if (*a++ != (u8)*b++)
			return 0;
	return 1;
}

/* sectors [first, first + n) of the disk in the drive to dst, the bar
 * showing done + i of total */
static void read_run(u8 drive, u32 first, u32 n, u8 *dst, u32 done, u32 total)
{
	u32 i;
	int tries;

	for (i = 0; i < n; i++) {
		for (tries = 0; read_sector(drive, first + i, dst + 512 * i); )
			if (++tries == 4)
				fail("THE DISK COULDN'T BE READ");
		if (!(i & 7))
			bar_fill(done + i, total, 0x55);
	}
}

/*
 * Disk 1 out, disk 2 in: wait for a disk that reads, and is disk 2 of
 * this set (its build number); anything else goes back out.
 */
static void get_disk2(u8 drive, u32 build, u32 len2, u8 *scratch)
{
	eject(drive);
	text_at(MSG_Y, "INSERT NUGGET LINUX DISK 2");
	for (;;) {
		u32 i;

		if (read_sector(drive, 0, scratch)) {
			for (i = 0; i < 300000; i++)	/* (about a second) */
				__asm__ __volatile__("nop");
			continue;
		}
		if (same(scratch, D2_MAGIC, 16) && be32(scratch + D2_BUILD_ID) == build &&
		    be32(scratch + D2_LEN) == len2)
			break;
		eject(drive);
		text_at(MSG_Y, "THAT ISN'T THIS SET'S DISK 2");
	}
	text_at(MSG_Y, "LOADING");
}

/* ---- unpacking ---- */
#define OUT_STEP	0x8000

static void gunzip_all(const u8 *in, u32 len, u8 *out, u32 out_total)
{
	const u8 *end = in + len;
	u8 *start = out;
	struct z_stream_s s;
	int r;

	s.workspace = malloc(zlib_inflate_workspacesize());
	if (!s.workspace)
		unpack_error("OUT OF MEMORY");
	while (in < end) {
		const u8 *p = in;
		u8 flg;

		if (end - p < 18 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8)
			unpack_error("NOT GZIP DATA");
		flg = p[3];
		p += 10;
		if (flg & 4)
			p += 2 + (p[0] | p[1] << 8);
		if (flg & 8)
			while (*p++)
				;
		if (flg & 16)
			while (*p++)
				;
		if (flg & 2)
			p += 2;
		if (zlib_inflateInit2(&s, -MAX_WBITS) != Z_OK)
			unpack_error("ZLIB INIT");
		s.next_in = p;
		s.avail_in = end - p;
		do {
			u32 room = (u32)s.next_in - (u32)out;

			if ((u32)s.next_in < (u32)out || room == 0)
				unpack_error("NO ROOM TO UNPACK");
			s.next_out = out;
			s.avail_out = room < OUT_STEP ? room : OUT_STEP;
			r = zlib_inflate(&s, Z_NO_FLUSH);
			out = s.next_out;
			bar_fill(out - start, out_total, 0xFF);
		} while (r == Z_OK);
		if (r != Z_STREAM_END)
			unpack_error("BAD COMPRESSED DATA");
		zlib_inflateEnd(&s);
		in = s.next_in + 8;		/* the CRC and size */
	}
}

void stage2_main(void)
{
	u32 len1 = hdr32(S2_PAYLOAD_LEN), len2 = hdr32(S2_PART2_LEN);
	u32 len = len1 + len2, s1 = (len1 + 511) / 512, s2 = (len2 + 511) / 512;
	u8 drive = *(volatile u8 *)(STAGE2_ADDR + S2_DRIVE);
	u32 size, i;
	/* (disk 1's part whole sectors, disk 2's straight after its bytes) */
	u8 *comp = (u8 *)((HEAP_ADDR - (s1 + s2) * 512) & ~1UL);
	u8 *part2 = comp + len1;
	const u8 *e;

	clear_screen();
	draw_penguin();
	text_at(PENGUIN_Y + PENGUIN_H + 12, "NUGGET LINUX");
	text_at(MSG_Y, "LOADING");
	bar_frame();
	if (drive == S2_DEV_PROFILE)
		pf_init();
	if (!len || (u32)comp < KERNEL_ADDR + 0x10000)
		fail("NO IMAGE ON THIS DISK");
	if (hdr32(S2_FLAGS) & S2_RAW) {
		/* (from the ProFile: reading it as is beats unpacking it) */
		if (KERNEL_ADDR + s1 * 512 > STAGE2_ADDR)
			fail("THE IMAGE IS TOO BIG");
		read_run(drive, PAYLOAD_SECTOR, s1, (u8 *)KERNEL_ADDR, 0, s1);
		goto go;
	}
	read_run(drive, PAYLOAD_SECTOR, s1, comp, 0, s1 + s2);
	if (len2) {
		/* (part2 may start mid-sector: read its sectors whole just
		 * above, then move them down; sector 0 goes to the heap) */
		u8 *at = comp + s1 * 512;

		get_disk2(drive, hdr32(S2_BUILD_ID), len2, (u8 *)HEAP_ADDR);
		read_run(drive, 1, s2, at, s1, s1 + s2);
		if (at != part2)
			memcpy(part2, at, len2);
	}
	/* the streams end with their total size, big endian */
	e = comp + len - 4;
	size = (u32)e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3];
	/*
	 * Unpacked, it may run on into where the compressed data was: what's
	 * been read by then is behind it (gunzip_all checks as it goes). It
	 * can't pass the end, though.
	 */
	if (KERNEL_ADDR + size > (u32)comp + len)
		fail("THE IMAGE IS TOO BIG");
	text_at(MSG_Y, "UNPACKING");
	bar_fill(0, 1, 0xff);
	hline_bytes(BAR_Y, BAR_X0, BAR_X1, 0);
	for (i = BAR_Y; i < BAR_Y + BAR_H; i++)
		hline_bytes(i, BAR_X0, BAR_X1, 0);
	gunzip_all(comp, len - 4, (u8 *)KERNEL_ADDR, size);
go:
	text_at(MSG_Y, "STARTING LINUX");
	__asm__ __volatile__("jmp (%0)" : : "a"(KERNEL_ADDR));
	__builtin_unreachable();
}
