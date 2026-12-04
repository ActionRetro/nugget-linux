/*
 * asmtest: the kernel's 68000 helpers (arch/m68k/lib/lib68000.S, built in
 * as test__muldi3 ...; asm/mul68000.h's mul_u32_u32) against libgcc's and
 * a plain byte loop, on the machine itself. Prints the failures and a
 * count of each test (test/asmtest.sh)
 */
#include <stdio.h>
#include <string.h>

typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
#define __always_inline inline __attribute__((always_inline))
#include "/src/linux/arch/m68k/include/asm/mul68000.h"

long long test__muldi3(long long, long long);
unsigned long long test__lshrdi3(unsigned long long, int);
long long test__ashrdi3(long long, int);
long long test__ashldi3(long long, int);
void *testmemcpy(void *, const void *, unsigned long);

static u64 seed = 0x123456789abcdefULL;
static u32 r32(void)
{
	seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
	return seed >> 32;
}

static const u32 edge[] = { 0, 1, 2, 0xffff, 0x10000, 0x7fffffff, 0x80000000,
			    0xffffffff, 0xfffffffe, 0x8000ffff, 0x12345678 };
#define NE (sizeof(edge) / sizeof(edge[0]))

static int bad;
static void fail(const char *what, u64 a, u64 b, u64 got, u64 want)
{
	if (bad++ < 12)
		printf("FAIL %s %016llx %016llx got %016llx want %016llx\n", what, a, b, got, want);
}

static u64 pick(int i)		/* edge values at both halves, then random */
{
	if (i < (int)(NE * NE))
		return (u64)edge[i / NE] << 32 | edge[i % NE];
	switch (r32() & 3) {
	case 0: return r32();
	case 1: return (u64)r32() << 32 | r32();
	case 2: return (u64)(r32() & 0xff) << 32 | r32();
	default: return (u64)r32() << 32;
	}
}

int main(void)
{
	static unsigned char src[300], dst[340], want[340];
	int i, n, s, d, len, mt = 0, st = 0, ct = 0;

	for (i = 0; i < 4000; i++) {
		u64 a = pick(i), b = pick((i * 7 + 3) % 4000);
		u32 x = (u32)a, y = (u32)(b >> (i & 1 ? 32 : 0));

		if ((u64)test__muldi3(a, b) != a * b)
			fail("muldi3", a, b, test__muldi3(a, b), a * b);
		if (mul_u32_u32(x, y) != (u64)x * y)
			fail("mul_u32_u32", x, y, mul_u32_u32(x, y), (u64)x * y);
		mt += 2;
		for (n = i % 8; n < 64; n += 8) {
			if (test__lshrdi3(a, n) != a >> n)
				fail("lshrdi3", a, n, test__lshrdi3(a, n), a >> n);
			if ((u64)test__ashrdi3(a, n) != (u64)((long long)a >> n))
				fail("ashrdi3", a, n, test__ashrdi3(a, n), (u64)((long long)a >> n));
			if ((u64)test__ashldi3(a, n) != a << n)
				fail("ashldi3", a, n, test__ashldi3(a, n), a << n);
			st += 3;
		}
	}
	for (i = 0; i < 300; i++)
		src[i] = r32();
	for (s = 0; s < 4; s++)
		for (d = 0; d < 4; d++)
			for (len = 0; len <= 260; len += (len < 72 ? 1 : 13)) {
				void *r;

				memset(dst, 0xa5, sizeof(dst));
				memset(want, 0xa5, sizeof(want));
				for (i = 0; i < len; i++)
					want[8 + d + i] = src[s + i];
				r = testmemcpy(dst + 8 + d, src + s, len);
				if (r != dst + 8 + d || memcmp(dst, want, sizeof(dst)))
					fail("memcpy", s * 16 + d, len, 0, 0);
				ct++;
			}
	printf("asmtest: %d multiplies, %d shifts, %d copies, %d failed\n", mt, st, ct, bad);
	return bad != 0;
}
