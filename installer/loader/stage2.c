// SPDX-License-Identifier: GPL-2.0
/*
 * Nugget Linux's loader for a Mac OS hard disk, stage 2: the floppy loader's
 * stage 2 (floppy/stage2.c), reading files with the File Manager instead of
 * the floppy with .Sony.
 *
 * Nugget Installer puts it in the System Folder as the data fork of
 * "NuggetLoader", after sysentry.S, which copies it to STAGE2_ADDR: the ROM
 * runs that data fork as the System's when chooser.S (in the volume's boot
 * blocks) has renamed the System to "NuggetLoader" because L was held. It
 * reads the compressed image from the files "Linux" (part 1, from floppy
 * disk 1) and "Linux 2" (part 2, from disk 2, if any) next to it, drawing a
 * progress bar. Then it takes over the machine: interrupts off, own stack,
 * decompress to KERNEL_ADDR with the kernel's own zlib, jump.
 *
 * The image is two gzip streams, the kernel then its ROMfs, followed by
 * their total size (4 bytes, big endian). The header's part2_len and
 * build_id are the floppies' (the installer copies them from disk 1's stage
 * 2); "Linux 2" starts with disk 2's 512-byte header (its build id and
 * length).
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
#include "../../src/linux/lib/decompress_inflate.c"

void *memcpy(void *d, const void *s, unsigned long n)
{
	u8 *dp = d;
	const u8 *sp = s;

	/* 68000: longs only need even addresses; 4x faster for big copies */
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

/* ---- header: magic + info filled in by sysentry.S and the installer, then the entry point ---- */

struct s2_header {
	char magic[16];
	u32 unused[2];
	u16 drive;		/* sysentry.S: the boot drive (BootDrive), for messages */
	u16 pad;
	u32 unused2;
	u32 part2_len;		/* installer: the longest disk 2 part, 0 for one disk */
	u32 build_id;		/* installer */
	u32 pad2[2];
};

struct d2_header {		/* the start of the file "Linux 2" */
	char magic[16];
	u32 build_id;
	u32 len;		/* compressed bytes that follow the header */
	char kind[16];		/* "NETWORKING", "DESKTOP": for messages */
};

_Static_assert(__builtin_offsetof(struct s2_header, drive) == S2_INFO_DRIVE, "layout");
_Static_assert(__builtin_offsetof(struct s2_header, part2_len) == S2_PART2_LEN, "layout");
_Static_assert(__builtin_offsetof(struct s2_header, build_id) == S2_BUILD_ID, "layout");
_Static_assert(sizeof(struct s2_header) == S2_ENTRY, "layout");

__attribute__((section(".header"), used))
struct s2_header s2_header = { .magic = "MacPlusLinuxBoot" };

void stage2_main(void);

__asm__(".section .entry,\"ax\"\n"
	".globl s2_entry\n"
	"s2_entry:\n"
	"	jmp	stage2_main\n"
	".text\n");

/* ---- Mac OS ROM services (only before we take over) ---- */

/* The File Manager's parameter block (IOParam). */
struct ioparam {
	u32 qLink;
	u16 qType;
	u16 ioTrap;
	u32 ioCmdAddr;
	u32 ioCompletion;
	short ioResult;
	u32 ioNamePtr;
	short ioVRefNum;
	short ioRefNum;
	u8 ioVersNum;
	u8 ioPermssn;
	u32 ioMisc;
	u32 ioBuffer;
	u32 ioReqCount;
	u32 ioActCount;
	u16 ioPosMode;
	u32 ioPosOffset;
} __attribute__((packed, aligned(2)));

#define FS_TRAP(name, word)						\
static short name(struct ioparam *p)					\
{									\
	register struct ioparam *a0 __asm__("a0") = p;			\
	register short d0 __asm__("d0");				\
	__asm__ __volatile__(".short " #word				\
			     : "=r"(d0), "+r"(a0)			\
			     :						\
			     : "d1", "d2", "a1", "memory", "cc");	\
	return d0;							\
}
FS_TRAP(mac_open, 0xA000)
FS_TRAP(mac_close, 0xA001)
FS_TRAP(mac_read, 0xA002)
FS_TRAP(mac_geteof, 0xA011)

static struct ioparam pb;

static void pb_clear(void)
{
	memset(&pb, 0, sizeof(pb));
}

/* Open a file (Pascal string name) for reading, in the default directory:
 * the one the ROM opened us from, the System Folder. */
static short open_file(const u8 *name, short *ref, u32 *eof)
{
	short e;

	pb_clear();
	pb.ioNamePtr = (u32)name;
	pb.ioVRefNum = 0;
	pb.ioPermssn = 1;		/* fsRdPerm */
	e = mac_open(&pb);
	if (e)
		return e;
	*ref = pb.ioRefNum;
	e = mac_geteof(&pb);
	*eof = pb.ioMisc;
	return e;
}

static void close_file(short ref)
{
	pb_clear();
	pb.ioRefNum = ref;
	mac_close(&pb);
}

static short read_at(short ref, u8 *buf, u32 off, u32 len)
{
	pb_clear();
	pb.ioRefNum = ref;
	pb.ioBuffer = (u32)buf;
	pb.ioReqCount = len;
	pb.ioPosMode = 1;		/* fsFromStart */
	pb.ioPosOffset = off;
	return mac_read(&pb);
}


/* ---- screen ---- */
#define SCREEN		((volatile u8 *)*(volatile u32 *)0x824)	/* ScrnBase */
#define ROWBYTES	64
#define BAR_Y		200
#define BAR_H		12
#define BAR_X0		8	/* in bytes: pixels 64..447 */
#define BAR_X1		56

static void hline_bytes(int y, int x0, int x1, u8 v)
{
	volatile u8 *p = SCREEN + y * ROWBYTES;
	int x;

	for (x = x0; x < x1; x++)
		p[x] = v;
}

static void bar_frame(void)
{
	int y;

	hline_bytes(BAR_Y - 2, BAR_X0 - 1, BAR_X1 + 1, 0xff);
	hline_bytes(BAR_Y + BAR_H + 1, BAR_X0 - 1, BAR_X1 + 1, 0xff);
	for (y = BAR_Y - 1; y <= BAR_Y + BAR_H; y++) {
		hline_bytes(y, BAR_X0 - 1, BAR_X1 + 1, 0x00);
		SCREEN[y * ROWBYTES + BAR_X0 - 1] = 0x01;
		SCREEN[y * ROWBYTES + BAR_X1] = 0x80;
	}
}

/*
 * Our icon over the ROM's Happy Mac, which sits in the 32x32 box at
 * (240,145). The desktop pattern repeats every 2 rows, so the rows 32 above
 * supply the background around the icon's outline.
 */
#include "../../floppy/icon.h"
#define ICON_X		30	/* in bytes: pixel 240 */
#define ICON_Y		145

static void draw_icon(void)
{
	int y, i;

	for (y = 0; y < 32; y++) {
		volatile u8 *dst = SCREEN + (ICON_Y + y) * ROWBYTES + ICON_X;
		volatile u8 *bg = dst - 32 * ROWBYTES;

		for (i = 0; i < 4; i++) {
			u8 d = icon_data[y] >> (24 - 8 * i);
			u8 m = icon_mask[y] >> (24 - 8 * i);

			dst[i] = (bg[i] & ~m) | (d & m);
		}
	}
}

/* Fill the bar to num/den; pattern lets read and decompress look different. */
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

/* Messages in the kernel's 8x8 font, doubled to 16x16, in a white box. */
#include "../../src/linux/lib/fonts/font_8x8.c"

#define MSG_Y	228

static u16 doubled(u8 b)
{
	u16 r = 0;
	int i;

	for (i = 0; i < 8; i++)
		if (b & (0x80 >> i))
			r |= 0xC000 >> (2 * i);
	return r;
}

static void message(const char *s)
{
	int len = 0, x, y, i;

	while (s[len])
		len++;
	for (y = MSG_Y - 6; y < MSG_Y + 22; y++)
		hline_bytes(y, 2, ROWBYTES - 2, 0x00);
	hline_bytes(MSG_Y - 7, 2, ROWBYTES - 2, 0xff);
	hline_bytes(MSG_Y + 22, 2, ROWBYTES - 2, 0xff);
	x = (ROWBYTES - 2 * len) / 2;
	for (i = 0; i < len; i++, x += 2) {
		const u8 *g = fontdata_8x8.data + 8 * (u8)s[i];

		for (y = 0; y < 8; y++) {
			u16 w = doubled(g[y]);
			volatile u8 *p = SCREEN + (MSG_Y + 2 * y) * ROWBYTES + x;

			p[0] = w >> 8;
			p[1] = w;
			p[ROWBYTES] = w >> 8;
			p[ROWBYTES + 1] = w;
		}
	}
}

static void halt_with(u8 pattern)
{
	hline_bytes(0, 0, ROWBYTES, pattern);
	for (;;)
		;
}

/* Decompressor error: say what it was, in capitals (the message box font). */
static void unpack_error(const char *x)
{
	static char buf[32];
	int i;

	for (i = 0; x[i] && i < 31; i++)
		buf[i] = (x[i] >= 'a' && x[i] <= 'z') ? x[i] - 32 : x[i];
	buf[i] = 0;
	message(buf);
	halt_with(0x55);
}

/* ---- main ---- */

#define CHUNK	(9 * 1024)	/* 18 sectors: an inner track is 12, outer 8-12 */

static void __attribute__((noreturn)) take_over(u8 *comp, u32 comp_len);

static const u8 linux_name[] = "\005Linux";
static const u8 disk2_name[] = "\007Linux 2";

static u32 done, total;

/* Read len bytes at off of a file into buf, advancing the progress bar. */
static void read_part(short ref, u8 *buf, u32 off, u32 len)
{
	u32 got = 0;

	while (got < len) {
		u32 n = len - got;

		if (n > CHUNK)
			n = CHUNK;
		if (read_at(ref, buf + got, off + got, n) != 0)
			halt_with(0xF0);
		got += n;
		done += n;
		bar_fill(done, total, 0xAA);
	}
}

/* "Linux 2" next to us, of this build: opens it and returns its length. */
static u32 open_part2(u8 *scratch, short *ref)
{
	const struct d2_header *h = (const void *)scratch;
	const char *m = D2_MAGIC;
	u32 eof;
	int i;

	if (open_file(disk2_name, ref, &eof) != 0) {
		message("NO LINUX 2 FILE");
		halt_with(0xF0);
	}
	if (eof < D2_HDR_SIZE || read_at(*ref, scratch, 0, D2_HDR_SIZE) != 0)
		halt_with(0xF0);
	for (i = 0; i < 16; i++)
		if (h->magic[i] != m[i])
			goto bad;
	if (h->build_id != s2_header.build_id || h->len > s2_header.part2_len ||
	    eof < D2_HDR_SIZE + h->len)
		goto bad;
	return h->len;
bad:
	message("LINUX 2: NOT OF THIS BUILD");
	halt_with(0xF0);
	return 0;
}

void stage2_main(void)
{
	u32 len1, len2 = 0;
	short ref;
	u8 *comp;

	/* Everything below is laid out for 4 MB (MemTop is the Mac OS global). */
	if (*(volatile u32 *)0x108 < 0x400000) {
		message("NEEDS 4 MB OF RAM");
		halt_with(0xF0);
	}
	draw_icon();
	if (open_file(linux_name, &ref, &len1) != 0) {
		message("NO LINUX FILE");
		halt_with(0xF0);
	}

	/*
	 * Compressed data ends by HEAP_ADDR (with room for the longest part 2;
	 * a shorter one leaves a gap), and the image decompresses up to it.
	 */
	total = len1 + s2_header.part2_len;
	comp = (u8 *)((HEAP_ADDR - total) & ~511UL);
	if ((u32)comp < COMP_FLOOR) {
		message("LINUX FILE TOO BIG");
		halt_with(0x0F);
	}
	bar_frame();
	read_part(ref, comp, 0, len1);
	close_file(ref);
	if (s2_header.part2_len) {
		short ref2;

		len2 = open_part2((u8 *)HEAP_ADDR, &ref2);
		total = len1 + len2;
		read_part(ref2, comp + len1, D2_HDR_SIZE, len2);
		close_file(ref2);
	}
	take_over(comp, total);
}

/*
 * Decompress the gzip streams at in (len bytes) to out, one after another.
 * The output grows up towards the input, which ends at most at HEAP_ADDR:
 * that's fine as long as it never passes what zlib has consumed, which is
 * checked before every 32 KB of output (also our chance to show progress).
 */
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
		if (flg & 4)			/* FEXTRA */
			p += 2 + (p[0] | p[1] << 8);
		if (flg & 8)			/* FNAME */
			while (*p++)
				;
		if (flg & 16)			/* FCOMMENT */
			while (*p++)
				;
		if (flg & 2)			/* FHCRC */
			p += 2;
		if (zlib_inflateInit2(&s, -MAX_WBITS) != Z_OK)
			unpack_error("ZLIB INIT");
		s.next_in = p;
		s.avail_in = end - p;
		do {
			u32 room = (u32)s.next_in - (u32)out;

			if ((u32)s.next_in < (u32)out || room == 0)
				halt_with(0xCC);	/* would overrun its input */
			s.next_out = out;
			s.avail_out = room < OUT_STEP ? room : OUT_STEP;
			r = zlib_inflate(&s, Z_NO_FLUSH);
			out = s.next_out;
			bar_fill(out - start, out_total, 0xFF);
		} while (r == Z_OK);
		if (r != Z_STREAM_END)
			unpack_error("BAD COMPRESSED DATA");
		zlib_inflateEnd(&s);
		in = s.next_in + 8;		/* skip the CRC and size */
	}
}

static const u8 *unpack_in;
static u32 unpack_len;

/* On our own stack (see take_over): unpack the image and start Linux. */
static void __attribute__((__noreturn__, __noinline__, __used__)) unpack_and_start(void)
{
	/* The streams end with their total size, big endian. */
	const u8 *e = unpack_in + unpack_len - 4;
	u32 size = (u32)e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3];

	if (KERNEL_ADDR + size > (u32)unpack_in + unpack_len)
		halt_with(0xCC);	/* can't fit below its input */
	message("UNPACKING - ABOUT A MINUTE");
	gunzip_all(unpack_in, unpack_len - 4, (u8 *)KERNEL_ADDR, size);
	message("STARTING LINUX");
	__asm__ __volatile__("jmp (%0)" : : "a"(KERNEL_ADDR));
	__builtin_unreachable();
}

static void __attribute__((noreturn)) take_over(u8 *comp, u32 comp_len)
{
	unpack_in = comp;
	unpack_len = comp_len;

	/* Stop the VIA and SCC from interrupting once Linux lowers the mask. */
	*(volatile u8 *)(0xEFE1FE + (14 << 9)) = 0x7f;	/* VIA IER: all off */
	*(volatile u8 *)(0xEFE1FE + (13 << 9)) = 0x7f;	/* VIA IFR: clear */

	/*
	 * No more Mac OS from here on: its low memory is about to be
	 * overwritten. Switch to our own stack in one go with the call, so
	 * that nothing (such as gunzip_all's locals) lives on the old one.
	 */
	__asm__ __volatile__("move.w #0x2700,%%sr\n\t"
			     "move.l %0,%%sp\n\t"
			     "jmp unpack_and_start" : : "i"(STACK_TOP) : "memory");
	__builtin_unreachable();
}
