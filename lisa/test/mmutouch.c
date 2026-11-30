/*
 * mmutouch r|w ADDR: read or write (back) the 16 bits at ADDR from a user
 * program (test/mmu.sh: the MMU should stop it short of the kernel). ADDR
 * may be "main" (this program's code) or "stack" (a variable of its own).
 * A fault kills it with SIGSEGV: the shell's $? is 139.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
	volatile unsigned short local = 0x1234, *p;
	unsigned short v;

	if (argc != 3)
		return 2;
	if (!strcmp(argv[2], "main"))
		p = (volatile unsigned short *)(unsigned long)main;
	else if (!strcmp(argv[2], "stack"))
		p = &local;
	else
		p = (volatile unsigned short *)strtoul(argv[2], 0, 0);
	printf("%s %08lx: ", argv[1], (unsigned long)p);
	fflush(stdout);
	v = *p;
	if (argv[1][0] == 'w')
		*p = v;
	printf("ok (%04x)\n", v);
	return 0;
}
