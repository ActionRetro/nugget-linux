// SPDX-License-Identifier: GPL-2.0
/*
 * A memory test for the Lisa, in stage 2's place (lisa/build/nugget-memtest.image,
 * from the ProFile boot block): all of the RAM but itself, its stack and
 * the screen, over and over, with patterns written through and read back
 * twice --
 *   each long its own address, and its complement (a stuck or shorted
 *   address line), all zeros, all ones, and a pseudo-random sequence (new
 *   each pass).
 * It counts, for each of the 68000's 16 data lines, the bits that read
 * back wrong (0 for 1, 1 for 0), and for each 128 KB of RAM the errors
 * there, and shows the last few (where, what was written, what came back).
 * A level 7 interrupt (the Lisa's parity error) is counted, not stopped at.
 * It runs until the Lisa is switched off.
 */
#include "layout.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

void memtest_main(void);

__attribute__((section(".header"), used))
static const u8 header[S2_ENTRY] = "NuggetLisaBoot";

#define STR_(x)	#x
#define STR(x)	STR_(x)
__asm__(".section .entry,\"ax\"\n"
	"	move.w	#0x2700, %sr\n"
	"	move.l	#" STR(STACK_TOP) ", %sp\n"
	"	jsr	catch_init\n"
	"	jmp	memtest_main\n"
	".text\n");

/* ---- exceptions: stop and say (stage2.c's); level 7: count it ---- */
void exc_report(u16 *f) __attribute__((noreturn, used));
volatile u32 nmi_count;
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
	"	jsr	exc_report\n"
	"nmi_stub:\n"
	"	addq.l	#1, nmi_count\n"
	"	rte\n");

void catch_init(void) __attribute__((used));
void catch_init(void)
{
	extern const u8 exc_stubs[], nmi_stub[];
	volatile u32 *vec;
	int n;

	__asm__("" : "=a"(vec) : "0"(0));
	for (n = 2; n < 64; n++)
		vec[n] = (u32)exc_stubs + 8 * (n - 2);
	vec[31] = (u32)nmi_stub;			/* level 7 */
	*(volatile u8 *)0xFCE800 = SCREEN >> 15;
}

/* ---- the screen (stage2.c's) ---- */
#define ROWBYTES	90
#define SCREEN_P	((volatile u8 *)SCREEN)

static void hline_bytes(int y, int x0, int x1, u8 v)
{
	volatile u8 *p = SCREEN_P + y * ROWBYTES;
	int x;

	for (x = x0; x < x1; x++)
		p[x] = v;
}

#include "../src/linux/lib/fonts/font_8x8.c"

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
	for (r = y - 2; r < y + 10; r++)
		hline_bytes(r, 0, ROWBYTES, 0);
	x = (ROWBYTES - 2 * len) / 2;
	for (i = 0; i < len; i++, x += 2) {
		const u8 *g = fontdata_8x8.data + 8 * (u8)s[i];

		for (r = 0; r < 8; r++) {
			u16 w = doubled(g[r]);
			volatile u8 *p = SCREEN_P + (y + r) * ROWBYTES + x;

			p[0] = w >> 8;
			p[1] = w;
		}
	}
}

static char *hex(char *p, u32 v, int digits)
{
	while (digits--)
		*p++ = "0123456789ABCDEF"[(v >> (4 * digits)) & 15];
	return p;
}

static char *str(char *p, const char *s)
{
	while (*s)
		*p++ = *s++;
	return p;
}

static char *dec(char *p, u32 v)
{
	char t[10];
	int n = 0;

	do
		t[n++] = '0' + v % 10;
	while (v /= 10);
	while (n)
		*p++ = t[--n];
	return p;
}

void exc_report(u16 *f)
{
	static char buf[48];
	u16 n = f[0], *fr = f + 1;
	char *p = str(buf, "EXCEPTION ");

	p = hex(p, n, 2);
	*p++ = ' ';
	if (n == 2 || n == 3) {
		p = hex(p, (u32)fr[1] << 16 | fr[2], 6);
		*p++ = ' ';
		fr += 4;
	}
	p = str(p, "PC ");
	p = hex(p, (u32)fr[1] << 16 | fr[2], 6);
	*p = 0;
	text_at(330, buf);
	for (;;)
		;
}

/* ---- the test ---- */
static const struct { u32 lo, hi; } regions[] = {
	{ 0x400, STAGE2_ADDR },				/* past the vectors */
	{ STAGE2_ADDR + STAGE2_SIZE, STACK_TOP - 0x1000 },	/* not our stack */
	{ STACK_TOP, SCREEN },
};
#define NREG	(sizeof(regions) / sizeof(regions[0]))

static u32 passes, errors, up[16], down[16], blocks[16];
#define NLAST	4
static struct { u32 addr, want, got; } last[NLAST];
static int nlast;

static u32 lfsr(u32 x)
{
	return (x >> 1) ^ (-(x & 1) & 0xD0000001u);
}

/*
 * Each pattern its own loop (a 68000 at 5 MHz: what's in the loop is what
 * a pass costs). check reads and compares; what differs goes to bad().
 */
static void bad(u32 a, u32 want, u32 got)
{
	u32 x = want ^ got;
	int b;

	errors++;
	for (b = 0; b < 32; b++)
		if (x & (1u << b)) {
			/* a long's high word is the first read: its bit b is data
			 * line b - 16 as its low word's bit b is line b */
			if (got & (1u << b))
				up[b & 15]++;
			else
				down[b & 15]++;
		}
	blocks[(a >> 17) & 15]++;
	last[nlast % NLAST].addr = a;
	last[nlast % NLAST].want = want;
	last[nlast % NLAST].got = got;
	nlast++;
}

static void run(int k, u32 seed, int write)
{
	unsigned r;

	for (r = 0; r < NREG; r++) {
		volatile u32 *p = (volatile u32 *)regions[r].lo;
		volatile u32 *e = (volatile u32 *)regions[r].hi;
		u32 v, g, seq = seed, c = k == 3 ? 0xffffffff : 0;

		switch (k) {
		case 0:
		case 1:
			for (; p < e; p++) {
				v = k ? ~(u32)p : (u32)p;
				if (write)
					*p = v;
				else if ((g = *p) != v)
					bad((u32)p, v, g);
			}
			break;
		case 2:
		case 3:
			if (write)
				for (; p < e; p++)
					*p = c;
			else
				for (; p < e; p++)
					if ((g = *p) != c)
						bad((u32)p, c, g);
			break;
		default:
			for (; p < e; p++) {
				seq = lfsr(seq);
				if (write)
					*p = seq;
				else if ((g = *p) != seq)
					bad((u32)p, seq, g);
			}
			break;
		}
	}
}

static void show(int k)
{
	static const char *const names[] = {
		"ADDRESSES", "COMPLEMENTS", "ZEROS", "ONES", "RANDOM",
	};
	char buf[48], *p;
	int i, line;

	p = str(buf, "PASS ");
	p = dec(p, passes);
	p = str(p, "  ");
	p = str(p, names[k]);
	*p = 0;
	text_at(56, buf);

	p = str(buf, "ERRORS ");
	p = dec(p, errors);
	p = str(p, "  PARITY NMI ");
	p = dec(p, nmi_count);
	*p = 0;
	text_at(76, buf);

	/* each data line: read as 1 (written 0), as 0 (written 1) */
	for (line = 0; line < 4; line++) {
		int hi = 15 - 4 * line;

		static const char *const label[] = {
			"D15-12: ", "D11-8:  ", "D7-4:   ", "D3-0:   ",
		};

		p = str(buf, label[line]);
		for (i = hi; i > hi - 4; i--) {
			p = hex(p, up[i] > 0xff ? 0xff : up[i], 2);
			*p++ = '/';
			p = hex(p, down[i] > 0xff ? 0xff : down[i], 2);
			if (i > hi - 3)
				*p++ = ' ';
		}
		*p = 0;
		text_at(96 + 14 * line, buf);
	}
	text_at(154, "(EACH LINE: READ 1 FOR 0 / READ 0 FOR 1)");

	/* each 128 KB */
	for (line = 0; line < 2; line++) {
		p = str(buf, line ? "1M-2M " : "0-1M  ");
		for (i = 8 * line; i < 8 * line + 8; i++) {
			p = hex(p, blocks[i] > 0xfff ? 0xfff : blocks[i], 3);
			if (i < 8 * line + 7)
				*p++ = ' ';
		}
		*p = 0;
		text_at(180 + 14 * line, buf);
	}
	text_at(208, "(ERRORS IN EACH 128 KB)");

	for (i = 0; i < NLAST; i++) {
		int j = nlast - 1 - i;

		if (j < 0) {
			text_at(234 + 14 * i, "");
			continue;
		}
		j %= NLAST;
		p = hex(buf, last[j].addr, 6);
		p = str(p, " WROTE ");
		p = hex(p, last[j].want, 8);
		p = str(p, " READ ");
		p = hex(p, last[j].got, 8);
		*p = 0;
		text_at(234 + 14 * i, buf);
	}
}

void memtest_main(void)
{
	u32 seed = 0x2b5e1d4a;
	int k;

	for (k = 0; k < 364; k++)
		hline_bytes(k, 0, ROWBYTES, 0);
	text_at(24, "NUGGET LINUX: MEMORY TEST");
	text_at(310, "IT RUNS UNTIL THE LISA IS SWITCHED OFF");
	for (;;) {
		for (k = 0; k < 5; k++) {
			show(k);
			run(k, seed, 1);
			run(k, seed, 0);
			run(k, seed, 0);	/* again: does it hold? */
		}
		seed = lfsr(seed ^ passes);
		passes++;
	}
}
