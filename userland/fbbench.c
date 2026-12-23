/*
 * fbbench: the screen's memory, how fast -- written, read, copied from RAM
 * a long at a time (and with -m, the 68040's move16: 16 bytes a burst) --
 * mapped each way the kernel can on the 68040: not serialized (macfb_serial
 * 0, Nugget Linux's), and serialized (1, as Linux had it). Run as root on
 * the desktop's screen: it draws over it (a stripe of gray), and puts the
 * setting back as it was. The 68030 has one way only (no-cache).
 *   fbbench [-m]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>

#define PARAM	"/sys/module/kernel/parameters/macfb_serial"
#define REPS	8

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static int setp(int v)
{
	FILE *f = fopen(PARAM, "w");

	if (!f)
		return -1;
	fprintf(f, "%d\n", v);
	fclose(f);
	return 0;
}

static int getp(void)
{
	FILE *f = fopen(PARAM, "r");
	int v = -1;

	if (f) {
		if (fscanf(f, "%d", &v) != 1)
			v = -1;
		fclose(f);
	}
	return v;
}

/* (16 bytes at a time, d and s on 16: move16) */
static void copy16(void *d, const void *s, long n)
{
	register const void *a0 __asm__("a0") = s;
	register void *a1 __asm__("a1") = d;

	__asm__ volatile("1:\n\t.word 0xf620, 0x9000\n\tsubq.l #1,%2\n\tbne 1b"	/* move16 (a0)+,(a1)+ */
			 : "+a"(a0), "+a"(a1), "+d"(n) : : "memory");
}

static void bench(int fd, long len, int m16)
{
	unsigned char *fb = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	unsigned long *l;
	unsigned char *ram;
	long n = len / 4, i, r;
	volatile unsigned long sink = 0;
	double t;

	if (fb == MAP_FAILED) {
		perror("mmap");
		return;
	}
	ram = aligned_alloc(16, len);
	memset(ram, 0x55, len);
	l = (unsigned long *)fb;
	t = now();
	for (r = 0; r < REPS; r++)
		for (i = 0; i < n; i++)
			l[i] = 0xAAAAAAAA;
	printf("  write   %6.2f MB/s\n", REPS * len / (now() - t) / 1e6);
	t = now();
	for (r = 0; r < REPS; r++)
		for (i = 0; i < n; i++)
			sink += l[i];
	printf("  read    %6.2f MB/s\n", REPS * len / (now() - t) / 1e6);
	t = now();
	for (r = 0; r < REPS; r++)
		memcpy(fb, ram, len);
	printf("  memcpy  %6.2f MB/s (RAM to the screen)\n", REPS * len / (now() - t) / 1e6);
	if (m16) {
		t = now();
		for (r = 0; r < REPS; r++)
			copy16(fb, ram, len / 16);
		printf("  move16  %6.2f MB/s (RAM to the screen)\n", REPS * len / (now() - t) / 1e6);
	}
	(void)sink;
	free(ram);
	munmap(fb, len);
}

int main(int argc, char **argv)
{
	struct fb_fix_screeninfo fix;
	int fd = open("/dev/fb0", O_RDWR), was = getp(), m16 = argc > 1 && !strcmp(argv[1], "-m");
	long len;

	if (fd < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix)) {
		perror("/dev/fb0");
		return 1;
	}
	len = (fix.line_length * 400L) & ~4095L;	/* (the top 400 rows: whole pages) */
	if (was < 0) {
		printf("the screen (no macfb_serial: one way only)\n");
		bench(fd, len, m16);
		return 0;
	}
	printf("not serialized (macfb_serial 0):\n");
	setp(0);
	bench(fd, len, m16);
	printf("serialized (macfb_serial 1):\n");
	setp(1);
	bench(fd, len, m16);
	setp(was);
	return 0;
}
