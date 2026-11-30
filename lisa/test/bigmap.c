/*
 * bigmap: the largest mmap(2) that succeeds now (without an MMU, each is
 * one run of contiguous pages: what fragmentation leaves), to 4 KB; with -h N, hold N KB of small mappings first (as
 * programs' heaps do) and free every other one, then try; with -n N,
 * just one of N KB.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

static int fits(long kb)
{
	void *p = mmap(0, kb * 1024, PROT_READ | PROT_WRITE,
		       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (p == MAP_FAILED)
		return 0;
	munmap(p, kb * 1024);
	return 1;
}

/* (a binary search: each failure is a line in the kernel's log) */
static long largest(long from)
{
	long lo = 0, hi = from / 4 + 1;	/* in 4 KB: lo fits, hi doesn't */

	while (hi - lo > 1) {
		long mid = (lo + hi) / 2;

		if (fits(mid * 4))
			lo = mid;
		else
			hi = mid;
	}
	return lo * 4;
}

int main(int argc, char **argv)
{
	long from = 512, hold = 0, i;
	void *small[256];

	if (argc > 2 && !strcmp(argv[1], "-n")) {
		long kb = atol(argv[2]);	/* that much, at once, or not */

		printf("mmap of %ld KB: %s\n", kb, fits(kb) ? "fine" : "FAILED");
		return 0;
	}
	if (argc > 2 && !strcmp(argv[1], "-h"))
		hold = atol(argv[2]) / 4;
	if (hold > 256)
		hold = 256;
	for (i = 0; i < hold; i++)
		small[i] = mmap(0, 4096, PROT_READ | PROT_WRITE,
				MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	for (i = 0; i < hold; i += 2)
		if (small[i] != MAP_FAILED)
			munmap(small[i], 4096);
	printf("largest mmap: %ld KB\n", largest(from));
	return 0;
}
