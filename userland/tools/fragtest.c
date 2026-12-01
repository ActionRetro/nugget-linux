/*
 * fragtest: does a program still start once memory is in pieces?
 *   fragtest
 * Takes all the free memory it can, a page (4 KB) at a time, then gives
 * back pages 1-7 of every 8 (by address), keeping the first it has of each:
 * lots of memory free again, but in pieces. /proc/buddyinfo, before and
 * after, shows the aligned blocks the kernel has (the last few are its
 * reserve, which a page at a time doesn't get). Then the biggest single
 * allocation it can get: past the biggest aligned block only with
 * mm/nommu.c's runs of pages (alloc_pages_run). And whether a BusyBox
 * command starts.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>

#define MAXP	1024
static unsigned long pg[MAXP];

static int cmp(const void *a, const void *b)
{
	unsigned long x = *(const unsigned long *)a, y = *(const unsigned long *)b;

	return x < y ? -1 : x > y;
}

static void show(const char *path)
{
	char b[512];
	int fd = open(path, O_RDONLY), n;

	if (fd < 0)
		return;
	while ((n = read(fd, b, sizeof(b))) > 0)
		write(1, b, n);
	close(fd);
}

static void *get(unsigned long len)
{
	void *p = mmap(0, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	return p == MAP_FAILED ? 0 : p;
}

int main(void)
{
	int n = 0, i, j, kept = 0, freed = 0;
	unsigned long k;
	pid_t pid;
	int st;

	while (n < MAXP && (pg[n] = (unsigned long)get(4096)))
		n++;
	qsort(pg, n, sizeof(pg[0]), cmp);
	printf("all taken:\n");
	show("/proc/buddyinfo");
	/* in each 32 KB (by address), keep the first page of ours there */
	for (i = 0; i < n; i = j) {
		unsigned long g = pg[i] >> 15;

		for (j = i; j < n && pg[j] >> 15 == g; j++)
			;
		for (k = i; k < (unsigned long)j; k++) {
			int edge = k == (unsigned long)i;

			if (edge) {
				kept++;
				continue;
			}
			munmap((void *)pg[k], 4096);
			freed++;
		}
	}
	printf("took %d pages; kept %d, gave back %d (%d KB)\n", n, kept, freed, freed * 4);
	show("/proc/buddyinfo");
	for (k = 2; k <= 16; k++) {
		void *p = get(k * 4096);

		printf("%2lu KB in one piece: %s\n", k * 4, p ? "yes" : "no");
		if (p)
			munmap(p, k * 4096);
	}
	pid = vfork();
	if (pid == 0) {
		execl("/bin/true", "true", (char *)0);
		_exit(127);
	}
	st = -1;
	if (pid > 0)
		waitpid(pid, &st, 0);
	printf("a BusyBox command (true): %s\n",
	       pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0 ? "started" : "did NOT start");
	return 0;
}
