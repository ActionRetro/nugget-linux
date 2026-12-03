/*
 * splitcheck: a mapping in two runs of RAM (lisa_split=force, or no run
 * long enough), checked: where its window starts, every byte kept, system
 * calls across the join (write(2) from it, read(2) into it), realloc as it
 * grows. "split ok" at the end, or what went wrong.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <signal.h>

#define LEN 16384

static int bad;

static void fail(const char *what, long at)
{
	printf("FAIL %s at %ld\n", what, at);
	bad = 1;
}

/* a child touches a: it must die of SIGSEGV (outside the mapping) */
static void outside(const char *what, volatile unsigned char *a)
{
	int st = 0;
	pid_t pid = vfork();

	if (pid == 0) {
		(void)*a;
		_exit(0);
	}
	waitpid(pid, &st, 0);
	if (WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV)
		printf("%s (%p): out of reach, as it should be\n", what, a);
	else
		fail(what, (long)a);
}

int main(void)
{
	unsigned char *p, *q, *r = NULL;
	int fd, i, n;
	char line[128];
	FILE *f;

	p = mmap(NULL, LEN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) {
		printf("FAIL mmap\n");
		return 1;
	}
	printf("mapping at %p: %s\n", p, ((unsigned long)p & 0x1ffff) ? "partway into a segment (two runs)" : "a segment's start");
	for (i = 0; i < LEN; i++)
		if (p[i])
			{ fail("not zeroed", i); break; }
	outside("just below it", p - 4);
	outside("just past it", p + LEN);
	for (i = 0; i < LEN; i++)
		p[i] = (unsigned char)(i * 7 + 3);
	for (i = 0; i < LEN; i++)
		if (p[i] != (unsigned char)(i * 7 + 3))
			{ fail("kept", i); break; }
	/* the kernel reading it (write(2)), and writing it (read(2)) */
	fd = open("/tmp/split.dat", O_RDWR | O_CREAT | O_TRUNC, 0600);
	if (fd < 0 || write(fd, p, LEN) != LEN)
		fail("write(2) from it", 0);
	q = malloc(LEN);
	lseek(fd, 0, SEEK_SET);
	if (!q || read(fd, q, LEN) != LEN || memcmp(p, q, LEN))
		fail("read back into another", 0);
	memset(p, 0, LEN);
	lseek(fd, 0, SEEK_SET);
	if (read(fd, p, LEN) != LEN || memcmp(p, q, LEN))
		fail("read(2) into it", 0);
	close(fd);
	unlink("/tmp/split.dat");
	free(q);
	munmap(p, LEN);		/* (room for realloc's) */
	/* realloc growing a block (a split one can't grow in place: copied) */
	for (n = 1024; n <= 24576; n += 3072) {
		unsigned char *t = realloc(r, n);

		if (!t) {
			FILE *m;

			fail("realloc", n);
			if ((m = fopen("/proc/meminfo", "r"))) {	/* (the memory then) */
				for (i = 0; i < 3 && fgets(line, sizeof(line), m); i++)
					fputs(line, stdout);
				fclose(m);
			}
			if ((m = fopen("/proc/buddyinfo", "r"))) {
				while (fgets(line, sizeof(line), m))
					fputs(line, stdout);
				fclose(m);
			}
			break;
		}
		for (i = 0; i < n - 3072 && i < n; i++)
			if (r && n > 1024 && t[i] != (unsigned char)(i * 13))
				{ fail("realloc kept", i); break; }
		r = t;
		for (i = 0; i < n; i++)
			r[i] = (unsigned char)(i * 13);
	}
	f = fopen("/proc/self/maps", "r");
	while (f && fgets(line, sizeof(line), f))
		fputs(line, stdout);
	if (f)
		fclose(f);
	printf(bad ? "split FAILED\n" : "split ok\n");
	return bad;
}
