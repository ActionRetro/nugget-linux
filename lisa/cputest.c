// SPDX-License-Identifier: GPL-2.0
/*
 * A CPU test for emulators, in stage 2's place (lisa/build/nugget-cputest.image,
 * from the ProFile boot block): groups of 64-bit and 32-bit arithmetic as
 * GCC compiles it for the kernel (adds, subtracts, negates, shifts,
 * multiplies -- the kernel's own __muldi3 and shifts, lib68000.S --,
 * compares, divides), each over the same pseudo-random
 * operands, each group's results folded into a checksum. The checksums go
 * to RESULTS (two longs a group, then DONE_MAGIC): run it on an emulator
 * that's right (MAME) and on one being checked (LisaEm), read them out,
 * and a group that differs names the instructions to look at. The screen
 * shows a bar per group as it goes.
 */
#include "layout.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef unsigned long long u64;
typedef long long s64;

#define RESULTS		0x1000
#define NGROUPS		24
#define ROUNDS		4096
#define DONE_MAGIC	0x43505554	/* "CPUT" */

void cputest_main(void);

__attribute__((section(".header"), used))
static const u8 header[S2_ENTRY] = "NuggetLisaBoot";

#define STR_(x)	#x
#define STR(x)	STR_(x)
__asm__(".section .entry,\"ax\"\n"
	"	move.w	#0x2700, %sr\n"
	"	move.l	#" STR(STACK_TOP) ", %sp\n"
	"	jmp	cputest_main\n"
	".text\n");

static u32 seed = 0x2545F491;

static u32 rnd(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed;
}

/* operands with the edges in: 0, 1, -1, 2^31, 2^32 and their kin */
static u64 operand(void)
{
	static const u64 edge[] = {
		0, 1, ~0ULL, 0x80000000ULL, 0x7fffffffULL, 0x100000000ULL,
		0xffffffffULL, 0xffffffff80000000ULL, 0x8000000000000000ULL,
		0x7fffffffffffffffULL, 0x200000ULL, 0xffffffff00000000ULL,
	};
	u32 r = rnd();

	switch (r & 7) {
	case 0:
		return edge[(r >> 3) % (sizeof(edge) / sizeof(edge[0]))];
	case 1:
		return rnd() & 0xffff;
	case 2:
		return (u64)(s64)(s32)rnd();
	case 3:
		return (u64)rnd() << (rnd() & 31);
	default:
		return (u64)rnd() << 32 | rnd();
	}
}

/* (noinline, through volatile: nothing folded at compile time) */
#define OP __attribute__((noinline))
static volatile u64 va, vb;
static volatile u32 vs;

OP static u64 g_add(u64 a, u64 b) { return a + b; }
OP static u64 g_sub(u64 a, u64 b) { return a - b; }
OP static u64 g_neg(u64 a, u64 b) { return -a; }
OP static u64 g_mul(u64 a, u64 b) { return a * b; }
OP static u64 g_shl(u64 a, u64 b) { return a << (b & 63); }
OP static u64 g_lshr(u64 a, u64 b) { return a >> (b & 63); }
OP static u64 g_ashr(u64 a, u64 b) { return (u64)((s64)a >> (b & 63)); }
OP static u64 g_scmp(u64 a, u64 b) { return ((s64)a < (s64)b) | ((s64)a == (s64)b) << 1 | ((s64)a >= 0) << 2; }
OP static u64 g_ucmp(u64 a, u64 b) { return (a < b) | (a == b) << 1 | (a > b) << 2; }
OP static u64 g_fits32(u64 a, u64 b) { return (s64)a == (s32)a; }
OP static u64 g_shl10(u64 a, u64 b) { return a << 10; }
OP static u64 g_shl11p10(u64 a, u64 b) { return (a << 11) + (a << 10); }
OP static u64 g_sext(u64 a, u64 b) { return (u64)(s64)(s32)a; }
OP static u64 g_mul32(u64 a, u64 b) { return (u64)(u32)a * (u32)b; }
OP static u64 g_absneg(u64 a, u64 b) { s64 k = (s32)a; u64 p = (u64)(k < 0 ? -(u32)k : (u32)k) * (u32)b; return k < 0 ? -(s64)p : (s64)p; }
/* 64 by 32, the kernel's way (lib/math/div64.c's __div64_32): libgcc's
 * 64-bit divides go through a GOT this binary doesn't fill in */
static u32 div64_32(u64 *n, u32 base)
{
	u64 rem = *n, b = base, res = 0, d = 1;
	u32 high = rem >> 32;

	if (high >= base) {
		high /= base;
		res = (u64)high << 32;
		rem -= (u64)(high * base) << 32;
	}
	while ((s64)b > 0 && b < rem) {
		b = b + b;
		d = d + d;
	}
	do {
		if (rem >= b) {
			rem -= b;
			res += d;
		}
		b >>= 1;
		d >>= 1;
	} while (d);
	*n = res;
	return rem;
}

OP static u64 g_udiv(u64 a, u64 b) { div64_32(&a, (u32)b | 1); return a; }
OP static u64 g_sdiv(u64 a, u64 b) { u64 q = (s64)a < 0 ? -a : a; div64_32(&q, (u32)b | 1); return (s64)a < 0 ? -q : q; }
OP static u64 g_umod(u64 a, u64 b) { return div64_32(&a, (u32)b | 1); }
OP static u64 g_mul16(u64 a, u64 b) { return (u32)((u16)a * (u16)b) | (u64)(u32)((s32)(short)a * (short)b) << 32; }
OP static u64 g_div16(u64 a, u64 b) { u16 d = (u16)b | 1; u32 n = (u32)a; return (n / d) | (u64)(n % d) << 32; }
OP static u64 g_rot(u64 a, u64 b) { u32 x = (u32)a, s = (u32)b & 31; return (x << s | x >> ((32 - s) & 31)) | (u64)(x >> s) << 32; }
OP static u64 g_sar32(u64 a, u64 b) { return (u64)(u32)((s32)a >> ((u32)b & 31)) | (u64)(u32)((s32)a >> 31) << 32; }
OP static u64 g_negx(u64 a, u64 b) { s64 x = (s64)a; return (u64)(x < 0 ? -x : x) ^ (u64)(-(s64)b); }
OP static u64 g_carry(u64 a, u64 b) { u64 s = a + b; return s ^ (s < a) ^ ((a - b) > a) << 1; }

static u64 (*const group[NGROUPS])(u64, u64) = {
	g_add, g_sub, g_neg, g_mul, g_shl, g_lshr, g_ashr, g_scmp,
	g_ucmp, g_fits32, g_shl10, g_shl11p10, g_sext, g_mul32, g_absneg, g_udiv,
	g_sdiv, g_umod, g_mul16, g_div16, g_rot, g_sar32, g_negx, g_carry,
};

/*
 * The 64-bit negate by hand (neg.l the low long, negx.l the high), each
 * case's result and the SR after each instruction, at MICRO: 4 longs a case
 */
#define MICRO		0x1200
static const u32 micro_in[][2] = {
	{ 0, 0 }, { 0, 1 }, { 1, 0 }, { 7, 5 }, { 0, 0x80000000 },
	{ 0xffffffff, 0xffffffff }, { 0x80000000, 0 }, { 0x12345678, 0x9abcdef0 },
};

static void micro(void)
{
	volatile u32 *out = (volatile u32 *)MICRO;
	unsigned int i;

	for (i = 0; i < sizeof(micro_in) / sizeof(micro_in[0]); i++) {
		u32 hi = micro_in[i][0], lo = micro_in[i][1];
		u16 sr1, sr2;

		__asm__ volatile("move.w #0x2700, %%sr\n\t"	/* X clear going in */
				 "neg.l	%1\n\t"
				 "move.w	%%sr, %2\n\t"
				 "negx.l	%0\n\t"
				 "move.w	%%sr, %3"
				 : "+d" (hi), "+d" (lo), "=d" (sr1), "=d" (sr2) : : "cc");
		out[i * 4] = hi;
		out[i * 4 + 1] = lo;
		out[i * 4 + 2] = sr1;
		out[i * 4 + 3] = sr2;
		/* the pair alone (nothing reading the flags between), then
		 * g_neg itself: at MICRO + 0x80, 4 longs a case */
		hi = micro_in[i][0];
		lo = micro_in[i][1];
		__asm__ volatile("neg.l	%1\n\t"
				 "negx.l	%0"
				 : "+d" (hi), "+d" (lo) : : "cc");
		out[32 + i * 4] = hi;
		out[32 + i * 4 + 1] = lo;
		{
			u64 r = g_neg((u64)micro_in[i][0] << 32 | micro_in[i][1], 0);

			out[32 + i * 4 + 2] = r >> 32;
			out[32 + i * 4 + 3] = (u32)r;
		}
	}
}

static void bar(int g, int n)
{
	volatile u8 *p = (volatile u8 *)SCREEN + (40 + g * 12) * 90 + 4;
	int i;

	for (i = 0; i < n && i < 80; i++)
		p[i] = 0xff;
}

void cputest_main(void)
{
	volatile u32 *res = (volatile u32 *)RESULTS;
	int g, i;

	for (i = 0; i < 90 * 364; i++)
		((volatile u8 *)SCREEN)[i] = 0;
	res[NGROUPS * 2] = 0;
	micro();
	for (g = 0; g < NGROUPS; g++) {
		u64 sum = 0;

		seed = 0x2545F491 + g;
		for (i = 0; i < ROUNDS; i++) {
			u64 r;

			va = operand();
			vb = operand();
			r = group[g](va, vb);
			sum = (sum << 7 | sum >> 57) ^ r;
			if (!(i & 63))
				bar(g, i / 64);
		}
		res[g * 2] = sum >> 32;
		res[g * 2 + 1] = (u32)sum;
	}
	res[NGROUPS * 2] = DONE_MAGIC;
	for (;;)
		;
}
