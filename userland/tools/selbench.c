/* selbench: what a select() costs when it doesn't wait (testing: the
 * Nano-X server selects on its clients' pipes and the keyboard's tty).
 * A pipe with a byte in it, selected N times: alone, then with the
 * controlling tty in the set too; and for comparison, getppid(), about
 * the least a system call can cost. */
#include <stdio.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/select.h>

#define N 500

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static void run(const char *what, int p, int tty)
{
	fd_set r;
	int i, max = p > tty ? p : tty;
	double t0 = now();

	for (i = 0; i < N; i++) {
		FD_ZERO(&r);
		FD_SET(p, &r);
		if (tty >= 0)
			FD_SET(tty, &r);
		select(max + 1, &r, NULL, NULL, NULL);
	}
	printf("%s: %.2f ms a select\n", what, (now() - t0) * 1000 / N);
}

int main(void)
{
	int p[2], tty = open("/dev/tty", O_RDONLY | O_NONBLOCK), i;
	double t0 = now();

	for (i = 0; i < N; i++)		/* the least a system call costs */
		getppid();
	printf("getppid: %.2f ms a call\n", (now() - t0) * 1000 / N);

	pipe(p);
	write(p[1], "x", 1);
	run("a pipe", p[0], -1);
	if (tty >= 0)
		run("a pipe and the tty", p[0], tty);
	else
		printf("no /dev/tty\n");
	return 0;
}
