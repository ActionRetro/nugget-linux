/* pingpong: round trips between two processes over a socketpair and a
 * pipe pair, timed (testing: is a wakeup a tick late?). The child is this
 * program again ("pingpong c RFD WFD"): no fork without an MMU. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/wait.h>

#define N 50

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static void run(const char *what, int crd, int cwr, int prd, int pwr)
{
	char c = 'x', a[12], b[12];
	int i;
	double t0;
	pid_t pid;

	snprintf(a, sizeof(a), "%d", crd);
	snprintf(b, sizeof(b), "%d", cwr);
	pid = vfork();
	if (pid == 0) {
		execl("/bin/pingpong", "pingpong", "c", a, b, (char *)NULL);
		_exit(1);
	}
	t0 = now();
	for (i = 0; i < N; i++) {
		write(pwr, &c, 1);
		read(prd, &c, 1);
	}
	printf("%s: %d round trips, %.1f ms each\n", what, N, (now() - t0) * 1000 / N);
	waitpid(pid, NULL, 0);
}

int main(int argc, char **argv)
{
	int s[2], p1[2], p2[2], i;
	char c;

	if (argc == 4) {		/* the child: echo */
		int rd = atoi(argv[2]), wr = atoi(argv[3]);

		for (i = 0; i < N; i++) {
			if (read(rd, &c, 1) != 1)
				break;
			write(wr, &c, 1);
		}
		return 0;
	}
	socketpair(AF_UNIX, SOCK_STREAM, 0, s);
	run("socketpair", s[1], s[1], s[0], s[0]);
	pipe(p1);
	pipe(p2);
	run("pipes", p1[0], p2[1], p2[0], p1[1]);
	return 0;
}
