/*
 * swapcheck KB SECS: KB of heap and 4 KB of static data filled with a
 * pattern of its own, then SECS of sleep (time to be swapped out and back,
 * test/swap.sh), then every word checked.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static unsigned int bss[1024];

static unsigned int pat(unsigned int i, unsigned int seed)
{
	return (i * 2654435761u) ^ seed;
}

int main(int argc, char **argv)
{
	int kb = argc > 1 ? atoi(argv[1]) : 16, secs = argc > 2 ? atoi(argv[2]) : 30;
	unsigned int n = kb * 256, i, bad = 0, seed = getpid() * 7919;
	unsigned int *p = malloc(n * 4);

	if (!p) {
		printf("swapcheck %d: no memory\n", getpid());
		return 1;
	}
	for (i = 0; i < n; i++)
		p[i] = pat(i, seed);
	for (i = 0; i < 1024; i++)
		bss[i] = pat(i, ~seed);
	sleep(secs);
	for (i = 0; i < n; i++)
		bad += p[i] != pat(i, seed);
	for (i = 0; i < 1024; i++)
		bad += bss[i] != pat(i, ~seed);
	printf("swapcheck %d: %d KB %s\n", getpid(), kb + 4,
	       bad ? "CHANGED" : "the same after its sleep");
	return bad != 0;
}
