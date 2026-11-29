/* fdsum: a checksum of each 4 KB piece of a disk (or file), to check the
 * floppy driver's reads against the image (MAME):
 *   fdsum /dev/fd0      lines "PIECE SUM", then "end"
 */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

static unsigned char b[4096];

int main(int argc, char **argv)
{
	int fd = argc > 1 ? open(argv[1], O_RDONLY) : -1, p = 0, j, n;

	if (fd < 0)
		return 1;
	while ((n = read(fd, b, sizeof(b))) > 0) {
		unsigned long s = 0;

		for (j = 0; j < n; j++)
			s = (s << 3 | s >> 29) + b[j];
		printf("%d %08lx\n", p++, s & 0xffffffff);
	}
	printf("end %d\n", n);
	return 0;
}
