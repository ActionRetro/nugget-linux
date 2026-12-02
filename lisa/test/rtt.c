/* test/rtt.c: round trips between two processes, as an app and the
 * desktop make them: a byte each way over a pipe, each side waiting in
 * select() -- or "rtt p", poll(); "rtt r", a read() that blocks
 * (test/rtt.sh). Prints the time each, 200 round trips. The child is this
 * program again ("rtt c MODE"): no fork without an MMU. */
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/select.h>
#include <poll.h>
#include <sys/wait.h>

#define N 200

static long ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static char mode = 's';

static void wait_in(int fd)
{
	if (mode == 's') {
		fd_set rd;

		FD_ZERO(&rd);
		FD_SET(fd, &rd);
		select(fd + 1, &rd, NULL, NULL, NULL);
	} else if (mode == 'p') {
		struct pollfd p = { fd, POLLIN, 0 };

		poll(&p, 1, -1);
	}			/* ('r': the read waits) */
}

static void say(const char *s) { write(1, s, strlen(s)); }

static void num(long v)
{
	char b[16];
	int k = 15;

	b[k] = 0;
	do
		b[--k] = '0' + v % 10;
	while (v /= 10);
	say(b + k);
}

int main(int argc, char **argv)
{
	int a[2], b[2], i;
	char c = 'x';
	long t0, t;
	pid_t p;

	if (argc > 1 && argv[1][0] != 'c')
		mode = argv[1][0];
	if (argc > 2)
		mode = argv[2][0];
	if (argc > 1 && argv[1][0] == 'c') {	/* the child: 3 in, 4 out */
		for (;;) {
			wait_in(3);
			if (read(3, &c, 1) != 1)
				return 0;
			write(4, &c, 1);
		}
	}
	pipe(a);
	pipe(b);
	p = vfork();
	if (p == 0) {
		dup2(a[0], 3);
		dup2(b[1], 4);
		char m[2] = { mode, 0 };

		execl("/bin/rtt", "rtt", "c", m, (char *)0);
		_exit(1);
	}
	close(a[0]);
	close(b[1]);
	t0 = ms();
	for (i = 0; i < N; i++) {
		write(a[1], &c, 1);
		wait_in(b[0]);
		read(b[0], &c, 1);
	}
	t = ms() - t0;
	close(a[1]);
	waitpid(p, NULL, 0);
	say(mode == 's' ? "select: " : mode == 'p' ? "poll: " : "read: ");
	num(t * 100 / N);
	say(" hundredths of a ms each\n");
	return 0;
}
