/*
 * cudawake [SECS]: the Mac set to power itself on again SECS seconds from
 * now (5 if not said), by the Cuda's power-up time -- for a switch of the
 * Color Classic's processor (cpuswitch, the desktop's CPU menu): the card
 * reads PRAM $B0 only from a cold start, so a switch is a power-off, then
 * on. Through /dev/adb (drivers/macintosh/adb.c: a CUDA packet passes to
 * the Cuda, its reply read back), on either processor:
 *   CUDA_GET_TIME (3): the Cuda's clock, its reply's bytes 3-6
 *   CUDA_POWERUP_TIME (0x0B): the time to power on, 4 bytes
 * It doesn't power off (poweroff does). Whether a machine honors the time
 * is its own: a Mac that doesn't stays off till its power key.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int cuda(int fd, const unsigned char *p, int n, unsigned char *r, int rn)
{
	if (write(fd, p, n) != n)
		return -1;
	return read(fd, r, rn);
}

int main(int argc, char **argv)
{
	unsigned char get[2] = { 1, 3 }, set[6] = { 1, 0x0B }, r[16];
	unsigned long t, secs = argc > 1 ? strtoul(argv[1], NULL, 10) : 5;
	int fd = open("/dev/adb", O_RDWR), n;

	if (fd < 0) {
		perror("cudawake: /dev/adb");
		return 1;
	}
	n = cuda(fd, get, 2, r, sizeof(r));
	if (n < 7) {
		fprintf(stderr, "cudawake: the Cuda's clock not read (%d)\n", n);
		return 1;
	}
	t = (unsigned long)r[3] << 24 | r[4] << 16 | r[5] << 8 | r[6];
	t += secs;
	set[2] = t >> 24, set[3] = t >> 16, set[4] = t >> 8, set[5] = t;
	n = cuda(fd, set, 6, r, sizeof(r));
	if (n < 0) {
		perror("cudawake: power-up time");
		return 1;
	}
	close(fd);
	return 0;
}
