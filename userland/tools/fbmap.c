/* fbmap: can a program map the screen (/dev/fb0)? (the SDK's NUG_DIRECT) */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>

int main(void)
{
	int fd = open("/dev/fb0", O_RDWR);
	void *p;

	if (fd < 0) {
		printf("open: %s\n", strerror(errno));
		return 1;
	}
	p = mmap(NULL, 64 * 342, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	printf("mmap: %p %s\n", p, p == MAP_FAILED ? strerror(errno) : "ok");
	return 0;
}
