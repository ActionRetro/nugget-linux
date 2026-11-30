/*
 * fbtest: the screen through /dev/fb0 (mmap: a window of the Lisa's MMU),
 * stripes drawn across it, and the mouse device opened; says what it got.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <sys/ioctl.h>

int main(void)
{
	struct fb_fix_screeninfo fix;
	struct fb_var_screeninfo var;
	int fd = open("/dev/fb0", O_RDWR), m, y;
	unsigned char *p;

	if (fd < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) || ioctl(fd, FBIOGET_VSCREENINFO, &var)) {
		printf("fbtest: no /dev/fb0\n");
		return 1;
	}
	p = mmap(0, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (p == MAP_FAILED) {
		printf("fbtest: mmap failed\n");
		return 1;
	}
	for (y = 200; y < 240; y++)
		memset(p + y * fix.line_length, (y & 4) ? 0xff : 0x00, fix.line_length);
	m = open("/dev/input/mice", O_RDONLY | O_NONBLOCK);
	printf("fbtest: %ux%u, %u bytes a line, mapped at %p (from %08lx); mouse %s\n",
	       var.xres, var.yres, fix.line_length, p, fix.smem_start,
	       m >= 0 ? "open" : "missing");
	return 0;
}
