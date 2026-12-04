/*
 * memsnap SECS:LABEL ...: after each SECS, the memory to Serial B
 * (/dev/ttyS1: test/serb-run.sh keeps it) -- meminfo's main lines, the free
 * blocks (buddyinfo), /proc/lisaswap, the page map (/proc/lisamap), and each process's name, state and
 * regions (/proc/N/maps), and the RAM disk's /tmp. Small (no stdio, no
 * malloc), so it barely changes what it measures.
 */
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/syscall.h>

static int out;
static char buf[2048];

static void say(const char *s) { write(out, s, strlen(s)); }

static void cat(const char *path)
{
	int fd = open(path, O_RDONLY), n;

	if (fd < 0)
		return;
	while ((n = read(fd, buf, sizeof(buf))) > 0)
		write(out, buf, n);
	close(fd);
}

struct d64 { unsigned long long ino; long long off; unsigned short len; unsigned char type; char name[]; };
static char dents[1024];

/* each entry of DIR: fn(its name) */
static void each(const char *dir, void (*fn)(const char *))
{
	int fd = open(dir, O_RDONLY | O_DIRECTORY), n, i;

	if (fd < 0)
		return;
	while ((n = syscall(SYS_getdents64, fd, dents, sizeof(dents))) > 0)
		for (i = 0; i < n; i += ((struct d64 *)(dents + i))->len)
			fn(((struct d64 *)(dents + i))->name);
	close(fd);
}

static void proc(const char *name)
{
	char p[40];

	if (name[0] < '0' || name[0] > '9')
		return;
	say("== ");
	say(name);
	say(" ");
	strcpy(p, "/proc/"), strcat(p, name), strcat(p, "/stat");
	cat(p);
	strcpy(p + 6 + strlen(name), "/maps");
	cat(p);
}

static void tmpfile(const char *name)
{
	char p[80];
	int fd;
	long n;

	if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))
		return;
	strcpy(p, "/tmp/"), strncat(p, name, 60);
	fd = open(p, O_RDONLY);
	n = fd < 0 ? -1 : lseek(fd, 0, SEEK_END);
	if (fd >= 0)
		close(fd);
	say("tmp ");
	say(name);
	say(" ");
	{
		char d[12], *q = d + 11;

		*q = 0;
		do
			*--q = '0' + n % 10;
		while ((n /= 10) > 0);
		say(q);
	}
	say("\n");
}

int main(int argc, char **argv)
{
	int i;

	out = open("/dev/ttyS1", O_WRONLY | O_NOCTTY);
	if (out < 0)
		return 1;
	for (i = 1; i < argc; i++) {
		char *l = strchr(argv[i], ':');

		sleep(atoi(argv[i]));
		say("=== ");
		say(l ? l + 1 : argv[i]);
		say("\n");
		cat("/proc/meminfo");
		cat("/proc/buddyinfo");
		say("lisaswap ");
		cat("/proc/lisaswap");
		cat("/proc/lisamap");
		each("/tmp", tmpfile);
		each("/proc", proc);
	}
	say("END\n");
	return 0;
}
