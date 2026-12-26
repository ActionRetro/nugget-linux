/*
 * memtest [MB] [PASSES]: the RAM tried from Linux -- MB of it (default:
 * most of what's free) taken, written with a pattern of its addresses,
 * left a while (a second, then longer each pass: memory that forgets,
 * its refresh wrong, shows only after a wait), read back; then the
 * pattern inverted. Each wrong word's physical place said (from
 * /proc/self/pagemap, as root), so a bad bank shows. PASSES 0: for ever,
 * Ctrl-C to stop. For the PowerPC card's 132 MB (boot601's MEMCjr
 * settings) and any other Nugget Mac.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/sysinfo.h>

static int pm = -1;

/* the physical address of p, or 0 when unknown */
static unsigned long long phys(const void *p)
{
	uint64_t e;
	long ps = sysconf(_SC_PAGESIZE);
	unsigned long v = (unsigned long)p;

	if (pm < 0 || pread(pm, &e, 8, (off_t)(v / ps) * 8) != 8 || !(e >> 63) || !(e & ((1ULL << 55) - 1)))
		return 0;
	return (e & ((1ULL << 55) - 1)) * ps + v % ps;
}

static unsigned long bad, shown;
static unsigned long bank_bad[16];		/* (by 16 MB of physical memory) */

static void check(volatile uint32_t *m, unsigned long n, uint32_t x)
{
	unsigned long i;

	for (i = 0; i < n; i++) {
		uint32_t w = (uint32_t)(i * 0x9E3779B1u) ^ x, v = m[i];

		if (v != w) {
			unsigned long long pa = phys((const void *)&m[i]);

			bad++;
			if (pa)
				bank_bad[(pa >> 24) & 15]++;
			if (shown++ < 20)
				printf("  wrong at %#llx: %08x, not %08x (bits %08x)\n", pa, v, w, v ^ w);
			m[i] = w;
		}
	}
}

int main(int argc, char **argv)
{
	struct sysinfo si;
	unsigned long mb, n, i, pass, passes = argc > 2 ? strtoul(argv[2], 0, 0) : 0;
	volatile uint32_t *m;

	sysinfo(&si);
	mb = argc > 1 ? strtoul(argv[1], 0, 0) : (unsigned long)((unsigned long long)si.freeram * si.mem_unit / 1048576 * 8 / 10);
	if (mb < 1)
		mb = 1;
	n = mb * 1048576 / 4;
	m = mmap(NULL, mb * 1048576, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
	if (m == MAP_FAILED) {
		printf("memtest: no %lu MB to take\n", mb);
		return 1;
	}
	mlock((void *)m, mb * 1048576);
	pm = open("/proc/self/pagemap", O_RDONLY);
	setvbuf(stdout, NULL, _IONBF, 0);
	printf("memtest: %lu MB (of %lu MB free); Ctrl-C stops\n", mb,
	       (unsigned long)((unsigned long long)si.freeram * si.mem_unit / 1048576));
	for (pass = 1; !passes || pass <= passes; pass++) {
		uint32_t x = pass & 1 ? 0x5A5A0F0Fu ^ (uint32_t)pass : ~(0x5A5A0F0Fu ^ (uint32_t)pass);
		unsigned wait = pass < 2 ? 1 : pass < 4 ? 5 : 20;
		unsigned long b0 = bad;

		for (i = 0; i < n; i++)
			m[i] = (uint32_t)(i * 0x9E3779B1u) ^ x;
		printf("pass %lu: written, %u s wait...", pass, wait);
		sleep(wait);
		check(m, n, x);
		printf(" %lu wrong (%lu in all)\n", bad - b0, bad);
		if (bad) {
			printf("  by 16 MB of RAM:");
			for (i = 0; i < 16; i++)
				if (bank_bad[i])
					printf(" %lu-%luMB:%lu", i * 16, i * 16 + 16, bank_bad[i]);
			printf("\n");
		}
	}
	return bad != 0;
}
