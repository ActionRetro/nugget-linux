/*
 * fdcopy: copy a floppy onto another disk, through memory, in as few parts
 * as memory allows (nuggetinstall's copy).
 *
 *   fdcopy FROM TO LABEL   drive numbers (0 internal, 1 external): the disk
 *                          to copy is in FROM now, and (another drive) the
 *                          disk to write in TO. The same drive: the disks
 *                          are swapped, a part at a time. LABEL names the
 *                          disk in messages ("Nugget Linux disk 1").
 *   fdcopy --wait DRIVE PROMPT   wait for supported media in the given drive.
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
 * buffers here are taken. On swaps, check the disk size and fingerprints
 * before writing. The driver verifies each track on flush.
 */
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fd.h>
#include "../floppy/macfd.h"
#include "../floppy/install-header.h"

#define CH	4096			/* a piece: a page */
#define NCH	(MACFD_HD_SIZE / CH)
#define RESERVE	8			/* pages left free, for the system */

static char *buf[NCH];
static char verify[512];
static char first[CH];			/* the disk's start, to know it again */
static char src[] = "/dev/fd0", dst[] = "/dev/fd0";
static int chunks;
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

static void transfer_error(const char *message, int sector, int error)
{
	char buf[32], *p = buf;

	say("\n");
	say(message);
	p = num(p, sector);
	if (error > 0) {
		memcpy(p, " (errno ", 8);
		p = num(p + 8, error);
		*p++ = ')';
	}
	*p++ = '\n';
	write(1, buf, p - buf);
}

static int wait_disk(const char *dev, int drive, const char *msg)
{
	int prompted = 0;

	for (;;) {
		int fd = open(dev, O_RDONLY);

		if (fd >= 0) {
			close(fd);
			return 0;
		}
		if (errno == EOPNOTSUPP) {
			say("Unsupported floppy format. Insert a supported disk.\n");
			if (ioctl(drive, FDEJECT, 0) < 0) {
				say("Could not eject the disk.\n");
				return -1;
			}
			prompted = 0;
		} else if (errno != ENOMEDIUM) {
			say("Could not open the floppy drive.\n");
			return -1;
		}
		if (!prompted) {
			say(msg);
			say("\n");
			prompted = 1;
		}
		sleep(1);
	}
}

static int eject(int k)
{
	return ioctl(k, FDEJECT, 0);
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

/* File already checked against the requested geometry. */
static int xfer(int fd, int a, int b, int out, const char *what,
		int part, int parts)
{
	char m[48], *e = m;
	int i, n, j;

	strcpy(m, what);
	e = num(m + strlen(m), part);
	*e++ = '/';
	e = num(e, parts);
	*e++ = ' ';
	write(1, m, e - m);
	if (lseek(fd, (long)a * CH, SEEK_SET) < 0)
		return -1;
	for (i = a; i < b; i++) {
		n = out ? write(fd, buf[i - a], CH) : read(fd, buf[i - a], CH);
		if (n != CH) {
			transfer_error(out ? "Write failed at sector " : "Read failed at sector ",
				       i * CH / 512, n < 0 ? errno : 0);
			return -1;
		}
		if ((i - a) % 8 == 7)
			say(".");
	}
	if (out && ioctl(fd, FDFLUSH, 0) < 0)
		return -1;
	/* Check the entire GCR part before ejecting. This also distinguishes
	 * a guest copy error from the emulator's raw GCR export problem.
	 */
	if (out && chunks * CH != MACFD_HD_SIZE) {
		if (lseek(fd, (long)a * CH, SEEK_SET) < 0)
			return -1;
		for (i = a; i < b; i++)
			for (j = 0; j < CH; j += sizeof(verify)) {
				n = read(fd, verify, sizeof(verify));
				if (n != sizeof(verify) || memcmp(verify, buf[i - a] + j, sizeof(verify))) {
					transfer_error(n != sizeof(verify) ? "Could not reread sector " :
						       "Data differed at sector ", (i * CH + j) / 512,
						       n < 0 ? errno : 0);
					return -1;
				}
			}
	}
	say("\n");
	return 0;
}

static unsigned long last_sum(int fd)
{
	unsigned long hash = 2166136261UL;
	int i, j;

	if (lseek(fd, (long)(chunks - 1) * CH, SEEK_SET) < 0)
		return 0;
	for (j = 0; j < CH; j += sizeof(verify)) {
		if (read(fd, verify, sizeof(verify)) != sizeof(verify))
			return 0;
		for (i = 0; i < sizeof(verify); i++)
			hash = (hash ^ (unsigned char)verify[i]) * 16777619UL;
	}
	return hash ? hash : 1;
}

static int same_start(int fd)
{
	int j;

	if (lseek(fd, 0, SEEK_SET) < 0)
		return 0;
	for (j = 0; j < CH; j += sizeof(verify))
		if (read(fd, verify, sizeof(verify)) != sizeof(verify) ||
		    memcmp(verify, first + j, sizeof(verify)))
			return 0;
	return 1;
}

static void swap_prompt(char *msg, const char *start, const char *label, const char *end)
{
	strcpy(msg, start);
	strncat(msg, label, 100);
	strcat(msg, end);
}

static int valid_drive(const char *s)
{
	return (s[0] == '0' || s[0] == '1') && !s[1];
}

int main(int argc, char **argv)
{
	char msg[160];
	const char *lab;
	int fd, n = 0, want, parts, p, a, b, ok, one;
	long size;
	unsigned long srcsum = 0, dstsum = 0;

	if (argc == 3 && !strcmp(argv[1], "--header") && valid_drive(argv[2])) {
		unsigned char header[40];

		src[7] = argv[2][0];
		fd = open(src, O_RDONLY);
		if (fd < 0)
			return 1;
		size = macfd_size(fd);
		ok = read(fd, first, 512) == 512 &&
		     nugget_header(fd, (unsigned char *)first, header, size) == 0;
		close(fd);
		return !ok || write(1, header, sizeof(header)) != sizeof(header);
	}
	if (argc == 4 && !strcmp(argv[1], "--wait") && valid_drive(argv[2])) {
		src[7] = argv[2][0];
		fd = open(src, O_RDONLY | O_NONBLOCK);
		if (fd < 0) {
			say("Could not open the floppy drive.\n");
			return 1;
		}
		return wait_disk(src, fd, argv[3]) < 0;
	}
	if (argc != 4 || !valid_drive(argv[1]) || !valid_drive(argv[2])) {
		say("usage: fdcopy FROM TO LABEL | fdcopy --wait DRIVE PROMPT | fdcopy --header DRIVE\n");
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
	if (fd < 0)
		return 1;
	size = macfd_size(fd);
	if ((size != MACFD_SS_SIZE && size != MACFD_DD_SIZE && size != MACFD_HD_SIZE) ||
	    read(fd, first, CH) != CH)
		return 1;
	chunks = size / CH;
	if (one)
		srcsum = last_sum(fd);
	close(fd);
	want = free_pages() - RESERVE;
	while (n < chunks && n < want) {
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
	parts = (chunks + n - 1) / n;
	for (p = 1; p <= parts; p++) {
		a = chunks * (p - 1) / parts;
		b = chunks * p / parts;
		if (one && p > 1) {
			/* the disk to copy, again: is it? */
			swap_prompt(msg, "Insert ", lab, " again, in the same drive.");
			for (;;) {
				if (wait_disk(src, ksrc, msg) < 0)
					return 1;
				fd = open(src, O_RDONLY);
				ok = fd >= 0 && macfd_size(fd) == size && same_start(fd) && last_sum(fd) == srcsum;
				if (fd >= 0)
					close(fd);
				if (ok)
					break;
				if (eject(ksrc) < 0)
					return 1;
				swap_prompt(msg, "That isn't ", lab, ". Insert it again.");
			}
		}
		fd = open(src, O_RDONLY);
		ok = fd >= 0 && macfd_size(fd) == size && xfer(fd, a, b, 0, "reading ", p, parts) == 0;
		if (fd >= 0)
			close(fd);
		if (!ok) {
			say("\n");
			return 1;
		}
		if (one && (eject(ksrc) < 0 ||
		    wait_disk(dst, kdst, p == 1 ?
			      "Insert the disk to install on, in the same drive. "
			      "Everything on it will be erased." :
			      "Insert the disk you are installing on again, in the same drive.") < 0))
			return 3;
		fd = open(dst, O_RDWR);
		if (fd < 0)
			return 3;
		if (macfd_size(fd) != size) {
			say("The target disk must have the same capacity as the source.\n");
			return 3;
		}
		if (one) {
			if (p == 1) {
				dstsum = last_sum(fd);
				ok = dstsum != srcsum || (parts == 1 && !same_start(fd));
			} else {
				ok = same_start(fd) && last_sum(fd) == dstsum;
			}
			if (!ok) {
				say("The target disk could not be distinguished from the source or was swapped.\n");
				return 3;
			}
		}
		ok = macfd_copy_edge(fd, size, (long)b * CH) == 0 &&
		     xfer(fd, a, b, 1, "writing ", p, parts) == 0;
		if (ok && one && p < parts)
			dstsum = last_sum(fd);
		close(fd);
		if (!ok) {
			say("\n");
			return 3;
		}
		if (one && p < parts && eject(kdst) < 0)
			return 3;
	}
	return 0;
}
