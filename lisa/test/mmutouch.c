/*
 * mmutouch r|w ADDR: read or write (back) the 16 bits at ADDR from a user
 * program (test/mmu.sh: the MMU should stop it short of the kernel). ADDR
 * may be "main" (this program's code) or "stack" (a variable of its own).
 * A fault kills it with SIGSEGV: the shell's $? is 139.
 * mmutouch s|S|o ADDR: have the kernel follow ADDR for it: write(2) 8 bytes
 * from it (the kernel reads them), read(2) 8 bytes into it from /dev/zero
 * (the kernel writes), open(2) it as a path. EFAULT: the kernel refused.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	volatile unsigned short local[4] = { 0x1234 }, *p;	/* (read(2)'s 8) */
	unsigned short v;

	if (argc != 3)
		return 2;
	if (!strcmp(argv[2], "main"))
		p = (volatile unsigned short *)(unsigned long)main;
	else if (!strcmp(argv[2], "stack"))
		p = local;
	else
		p = (volatile unsigned short *)strtoul(argv[2], 0, 0);
	printf("%s %08lx: ", argv[1], (unsigned long)p);
	fflush(stdout);
	if (strchr("sSo", argv[1][0])) {
		int fd = argv[1][0] == 'S' ? open("/dev/zero", O_RDONLY) :
			 open("/dev/null", O_WRONLY), n;

		if (argv[1][0] == 's')
			n = write(fd, (void *)p, 8);
		else if (argv[1][0] == 'S')
			n = read(fd, (void *)p, 8);
		else
			n = open((const char *)p, O_RDONLY);
		if (n < 0)
			printf("%s\n", errno == EFAULT ? "EFAULT" : strerror(errno));
		else
			printf("ok (%d)\n", n);
		return 0;
	}
	v = *p;
	if (argv[1][0] == 'w')
		*p = v;
	printf("ok (%04x)\n", v);
	return 0;
}
