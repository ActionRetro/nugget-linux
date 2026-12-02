/*
 * fragcheck N SECS: N mappings of 4 KB each filled with a pattern of its
 * own, every other one unmapped (memory in pieces: free pages between the
 * kept ones), then SECS of sleep (time for compaction to move what's left,
 * test/compact.sh), then every word of the rest checked.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/mman.h>

#define MAXN 64

static unsigned int pat(unsigned int i, unsigned int seed)
{
	return (i * 2654435761u) ^ seed;
}

int main(int argc, char **argv)
{
	int n = argc > 1 ? atoi(argv[1]) : 16, secs = argc > 2 ? atoi(argv[2]) : 30;
	unsigned int *m[MAXN], seed = getpid() * 7919, bad = 0, i;
	int k, kept = 0;

	if (n > MAXN)
		n = MAXN;
	for (k = 0; k < n; k++) {
		m[k] = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (m[k] == MAP_FAILED) {
			n = k;
			break;
		}
		for (i = 0; i < 1024; i++)
			m[k][i] = pat(i + k * 1024, seed);
	}
	for (k = 0; k < n; k += 2)
		munmap(m[k], 4096);
	sleep(secs);
	for (k = 1; k < n; k += 2, kept++)
		for (i = 0; i < 1024; i++)
			bad += m[k][i] != pat(i + k * 1024, seed);
	printf("fragcheck %d: %d x 4 KB %s\n", getpid(), kept,
	       bad ? "CHANGED" : "the same after its sleep");
	return bad != 0;
}
