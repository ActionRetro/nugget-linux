/*
 * cpubench: the processor and memory as a program sees them, each test's
 * time an operation -- to tell a slow cache, slow RAM or a slow FPU apart
 * (ClassiCube ran 3x slower on the Color Classic than its work said).
 * In 68k assembly, so the compiler can't change what's timed. In cycles
 * too, at the MHz given (43 by default: the CC's; the IIfx 40).  cpubench [MHz]
 */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static double mhz = 43;

static void report(const char* what, double secs, double n)
{
	double ns = secs * 1e9 / n;

	printf("  %-34s %7.1f ns  %5.1f cycles\n", what, ns, ns * mhz / 1000);
}

/* (n times: subq, bne -- an integer loop's two instructions) */
static void loop_int(long n)
{
	__asm__ volatile("1: subql #1,%0\n\tbnes 1b" : "+d"(n));
}

/* (n times 8 fmul, each on its own register: the FPU's rate) */
static void loop_fmul(long n)
{
	__asm__ volatile(
		"fmovel #1,%%fp0\n\tfmovel #1,%%fp1\n\tfmovel #1,%%fp2\n\tfmovel #1,%%fp3\n\t"
		"fmovel #1,%%fp4\n\tfmovel #1,%%fp5\n\tfmovel #1,%%fp6\n\tfmovel #1,%%fp7\n"
		"1: fmulx %%fp7,%%fp0\n\tfmulx %%fp7,%%fp1\n\tfmulx %%fp7,%%fp2\n\tfmulx %%fp7,%%fp3\n\t"
		"fmulx %%fp7,%%fp4\n\tfmulx %%fp7,%%fp5\n\tfmulx %%fp7,%%fp6\n\tfmulx %%fp7,%%fp0\n\t"
		"subql #1,%0\n\tbnes 1b"
		: "+d"(n) : : "fp0", "fp1", "fp2", "fp3", "fp4", "fp5", "fp6", "fp7");
}

/* (n times 4 fdiv) */
static void loop_fdiv(long n)
{
	__asm__ volatile(
		"fmovel #3,%%fp0\n\tfmovel #1,%%fp1\n"
		"1: fdivx %%fp1,%%fp0\n\tfdivx %%fp1,%%fp0\n\tfdivx %%fp1,%%fp0\n\tfdivx %%fp1,%%fp0\n\t"
		"subql #1,%0\n\tbnes 1b"
		: "+d"(n) : : "fp0", "fp1");
}

/* (n times 4 fmove.l to an integer: C's float-to-int, the right way) */
static void loop_fmovel(long n)
{
	long t;

	__asm__ volatile(
		"fmovel #3,%%fp0\n"
		"1: fmovel %%fp0,%1\n\tfmovel %%fp0,%1\n\tfmovel %%fp0,%1\n\tfmovel %%fp0,%1\n\t"
		"subql #1,%0\n\tbnes 1b"
		: "+d"(n), "=d"(t) : : "fp0");
}

/* (reads, a long each 16 bytes: a cache line each -- len bytes, reps times) */
static void loop_read(const char* p, long len, long reps)
{
	__asm__ volatile(
		"2: movel %1,%%a0\n\tmovel %2,%%d1\n"
		"1: tstl %%a0@\n\tlea %%a0@(16),%%a0\n\tsubql #1,%%d1\n\tbnes 1b\n\t"
		"subql #1,%0\n\tbnes 2b"
		: "+d"(reps) : "a"(p), "d"(len / 16) : "a0", "d1", "memory");
}

static void loop_write(char* p, long len, long reps)
{
	__asm__ volatile(
		"2: movel %1,%%a0\n\tmovel %2,%%d1\n"
		"1: clrl %%a0@\n\tlea %%a0@(16),%%a0\n\tsubql #1,%%d1\n\tbnes 1b\n\t"
		"subql #1,%0\n\tbnes 2b"
		: "+d"(reps) : "a"(p), "d"(len / 16) : "a0", "d1", "memory");
}

/* (reads, a long each, one after another: len bytes, reps times) */
static void loop_seq(const char* p, long len, long reps)
{
	__asm__ volatile(
		"2: movel %1,%%a0\n\tmovel %2,%%d1\n"
		"1: tstl %%a0@+\n\ttstl %%a0@+\n\ttstl %%a0@+\n\ttstl %%a0@+\n\tsubql #1,%%d1\n\tbnes 1b\n\t"
		"subql #1,%0\n\tbnes 2b"
		: "+d"(reps) : "a"(p), "d"(len / 16) : "a0", "d1", "memory");
}

/* (straight code of n KB, addq after addq, called over and over: past the
 * 68040's 4 KB instruction cache each line comes from RAM again -- the
 * cycles an instruction then) */
#define CODE(n) \
__asm__(".text\n.even\ncode" #n ":\n.rept " #n "*512\naddql #1,%d0\n.endr\nrts\n"); \
extern void code##n(void);
CODE(1) CODE(2) CODE(3) CODE(4) CODE(6) CODE(8) CODE(16) CODE(24) CODE(32) CODE(48) CODE(64)

static void run_code(void (*f)(void), long reps)
{
	while (reps--)
		__asm__ volatile("jsr %0@" : : "a"(f) : "d0", "memory");
}

int main(int argc, char** argv)
{
	char* big = malloc(4 << 20);
	double t;
	long i;

	if (argc > 1)
		mhz = atof(argv[1]);
	for (i = 0; i < (4 << 20); i += 4096)
		big[i] = 0;
	printf("cpubench (cycles at %.0f MHz)\n", mhz);
	t = now(), loop_int(10000000), report("integer loop (subq+bne)", now() - t, 10000000);
	t = now(), loop_fmul(1000000), report("fmul", now() - t, 8000000);
	t = now(), loop_fdiv(250000), report("fdiv", now() - t, 1000000);
	t = now(), loop_fmovel(1000000), report("fmove.l float to int", now() - t, 4000000);
	t = now(), loop_read(big, 2048, 4000), report("read, in the cache (2 KB)", now() - t, 2048 / 16 * 4000.0);
	t = now(), loop_seq(big, 2048, 2000), report("read, sequential longs (2 KB)", now() - t, 2048 / 4 * 2000.0);
	t = now(), loop_read(big, 4 << 20, 4), report("read, a new cache line (4 MB)", now() - t, (4 << 20) / 16 * 4.0);
	t = now(), loop_seq(big, 4 << 20, 4), report("read, sequential longs (4 MB)", now() - t, (4 << 20) / 4 * 4.0);
	t = now(), loop_write(big, 2048, 4000), report("write, in the cache (2 KB)", now() - t, 2048 / 16 * 4000.0);
	t = now(), loop_write(big, 4 << 20, 4), report("write, a new cache line (4 MB)", now() - t, (4 << 20) / 16 * 4.0);
	{
		/* (the working set's size against the time a read: where a
		 * second-level cache ends -- the IIfx's 32 KB -- the time steps up) */
		static const int kb[] = { 1, 4, 8, 16, 24, 28, 32, 40, 48, 64, 128, 512 };
		char what[64];

		for (i = 0; i < (long)(sizeof(kb) / sizeof(kb[0])); i++) {
			long len = kb[i] * 1024L, reps = (8L << 20) / len;

			loop_read(big, len, 1);
			t = now(), loop_read(big, len, reps);
			sprintf(what, "read, a line each 16 B, %d KB", kb[i]);
			report(what, now() - t, len / 16 * (double)reps);
		}
	}
	{
		static struct { void (*f)(void); int kb; } c[] = {
			{ code1, 1 }, { code2, 2 }, { code3, 3 }, { code4, 4 }, { code6, 6 }, { code8, 8 }, { code16, 16 },
			{ code24, 24 }, { code32, 32 }, { code48, 48 }, { code64, 64 } };
		char what[64];

		for (i = 0; i < (long)(sizeof(c) / sizeof(c[0])); i++) {
			long reps = 4096 / c[i].kb;

			run_code(c[i].f, 1);
			t = now(), run_code(c[i].f, reps);
			sprintf(what, "code, %d KB straight", c[i].kb);
			report(what, now() - t, (double)reps * c[i].kb * 512);
		}
	}
	return 0;
}
