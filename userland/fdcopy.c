/*
 * fdcopy: copy a floppy onto another disk, through memory, in as few parts
 * as memory allows (nuggetinstall's copy).
 *
 *   fdcopy FROM TO LABEL   drive numbers (0 internal, 1 external): the disk
 *                          to copy is in FROM now, and (another drive) the
 *                          disk to write in TO. The same drive: the disks
 *                          are swapped, a part at a time. LABEL names the
 *                          disk in messages ("Nugget Linux disk 1").
 *
 * Exit: 0 copied, 1 couldn't read it, 2 not enough memory, 3 writing failed.
 * Ejects nothing at the end (nuggetinstall does).
 *
 * Why C: the shell script before it held each part in /tmp and ran dd,
 * cmp, eject ... for every step. Each of those needs 32 KB of memory in
 * one piece to start, which a part in /tmp leaves few of: with the desktop
 * disk 2 (~460 KB free) it failed halfway. Here one process takes its
 * buffers once, a page at a time (mmap: malloc's header would make each
 * piece need two pages in one piece), and starts nothing.
 *
 * Each drive is held open (O_NONBLOCK: that works with no disk in) for the
 * whole copy, which keeps the driver's track buffers (32 KB) allocated:
 * they'd go back on the last close, and might not fit again once the
 * buffers here are taken. That open also ejects, and says when a disk is
 * in (MACFD_STATUS). The disk to copy, put back in, is checked against its
 * first 4 KB.
 */
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fd.h>

#define MACFD_STATUS	_IOR(2, 0x60, int)	/* (floppy.c) bit 0: a disk in */
#define CH	4096			/* a piece: a page */
#define NCH	200			/* a disk: 800 KB */
#define RESERVE	8			/* pages left free, for the system */

static char *buf[NCH];
static char first[CH];			/* the disk's start, to know it again */
static char src[] = "/dev/fd0", dst[] = "/dev/fd0";
static int ksrc, kdst;			/* the drives, held open */

static void say(const char *s)
{
	write(1, s, strlen(s));
}

static char *num(char *e, int v)
{
	char t[8];
	int n = 0;

	do
		t[n++] = '0' + v % 10;
	while (v /= 10);
	while (n)
		*e++ = t[--n];
	return e;
}

static int disk_in(int k)
{
	int st = 0;

	return ioctl(k, MACFD_STATUS, &st) == 0 && (st & 1);
}

static void wait_disk(int k, const char *msg)
{
	if (disk_in(k))
		return;
	say(msg);
	while (!disk_in(k))
		sleep(1);
}

static void eject(int k)
{
	ioctl(k, FDEJECT, 0);
}

/* MemFree, in pages: how many buffers to ask for (asking past it has the
 * kernel print a failure) */
static int free_pages(void)
{
	char m[512], *p;
	int fd = open("/proc/meminfo", O_RDONLY), n = 0, v = 0;

	if (fd >= 0) {
		n = read(fd, m, sizeof(m) - 1);
		close(fd);
	}
	m[n > 0 ? n : 0] = 0;
	p = strstr(m, "MemFree:");
	if (!p)
		return NCH;
	for (p += 8; *p == ' '; p++)
		;
	while (*p >= '0' && *p <= '9')
		v = v * 10 + *p++ - '0';
	return v / 4;
}

/* pieces a..b-1 of the disk in dev, into (out 0) or out of (1) the buffers */
static int xfer(const char *dev, int a, int b, int out, const char *what,
		int part, int parts)
{
	char m[48], *e = m;
	int fd, i, n;

	fd = open(dev, out ? O_WRONLY | O_TRUNC : O_RDONLY);
	if (fd < 0)
		return -1;
	strcpy(m, what);
	e = num(m + strlen(m), part);
	*e++ = '/';
	e = num(e, parts);
	*e++ = ' ';
	write(1, m, e - m);
	if (lseek(fd, (long)a * CH, SEEK_SET) < 0) {
		close(fd);
		return -1;
	}
	for (i = a; i < b; i++) {
		n = out ? write(fd, buf[i - a], CH) : read(fd, buf[i - a], CH);
		if (n != CH) {
			close(fd);
			return -1;
		}
		if ((i - a) % 8 == 7)
			say(".");
	}
	/* (close doesn't say if the last track failed: the flush does) */
	if (out && ioctl(fd, FDFLUSH, 0) < 0) {
		close(fd);
		return -1;
	}
	close(fd);
	say("\n");
	return 0;
}

int main(int argc, char **argv)
{
	char msg[160];
	const char *lab;
	int fd, n = 0, want, parts, p, a, b, ok, one;

	if (argc != 4 || (argv[1][0] != '0' && argv[1][0] != '1') ||
	    (argv[2][0] != '0' && argv[2][0] != '1')) {
		say("usage: fdcopy FROM TO LABEL\n");
		return 2;
	}
	src[7] = argv[1][0];
	dst[7] = argv[2][0];
	one = src[7] == dst[7];
	lab = argv[3];
	ksrc = open(src, O_RDONLY | O_NONBLOCK);
	kdst = one ? ksrc : open(dst, O_RDONLY | O_NONBLOCK);
	if (ksrc < 0 || kdst < 0)
		return 1;
	/* the first read has the driver take its buffers, before ours */
	fd = open(src, O_RDONLY);
	if (fd < 0 || read(fd, first, CH) != CH)
		return 1;
	close(fd);
	want = free_pages() - RESERVE;
	while (n < NCH && n < want) {
		buf[n] = mmap(NULL, CH, PROT_READ | PROT_WRITE,
			      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (buf[n] == MAP_FAILED)
			break;
		n++;
	}
	if (n < 16) {
		say("Not enough free memory to copy the disk.\n");
		return 2;
	}
	parts = (NCH + n - 1) / n;
	for (p = 1; p <= parts; p++) {
		a = NCH * (p - 1) / parts;
		b = NCH * p / parts;
		if (one && p > 1) {
			/* the disk to copy, again: is it? */
			strcat(strcat(strcpy(msg, "Insert "), lab), " again, in the same drive.\n");
			for (;;) {
				wait_disk(ksrc, msg);
				fd = open(src, O_RDONLY);
				ok = fd >= 0 && read(fd, buf[0], CH) == CH && !memcmp(buf[0], first, CH);
				if (fd >= 0)
					close(fd);
				if (ok)
					break;
				eject(ksrc);
				strcat(strcat(strcpy(msg, "That isn't "), lab), ". Insert it again.\n");
			}
		}
		if (xfer(src, a, b, 0, "reading ", p, parts) < 0) {
			say("\n");	/* (nuggetinstall says what went wrong) */
			return 1;
		}
		if (one) {
			eject(ksrc);
			wait_disk(kdst, p == 1 ?
				  "Insert the disk to install on, in the same drive. "
				  "Everything on it will be erased.\n" :
				  "Insert the disk you are installing on again, in the same drive.\n");
		}
		if (xfer(dst, a, b, 1, "writing ", p, parts) < 0) {
			say("\n");
			return 3;
		}
		if (one && p < parts)
			eject(kdst);
	}
	return 0;
}
