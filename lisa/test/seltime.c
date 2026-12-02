/* test/seltime.c: how long a select() with a short timeout really sleeps
 * (test/seltime.sh): 50 of 30 ms, then 50 of 1 ms, in ms each */
#include <stdio.h>
#include <time.h>
#include <sys/select.h>

static long ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

int main(void)
{
	int k, i;
	static const int to[2] = { 30, 1 };

	for (k = 0; k < 2; k++) {
		long t0 = ms();

		for (i = 0; i < 50; i++) {
			struct timeval tv = { 0, to[k] * 1000 };

			select(0, NULL, NULL, NULL, &tv);
		}
		printf("select %d ms: %ld ms each\n", to[k], (ms() - t0) / 50);
	}
	return 0;
}
