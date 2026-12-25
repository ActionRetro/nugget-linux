/*
 * memcregs: the LC 575's memory controller (MEMCjr, at 0x50F0E000 -- MAME's
 * djmemc.cpp: 0x5000E000 mirrored by 0x00FC0000) as each CPU's ROM left it,
 * its first 256 bytes as longs, by /dev/mem. Run on the 68040 and on the
 * PowerPC card: what differs is how the card's ROM set up the RAM (it says
 * 36 MB; the 68040's ROM, 132).
 *
 *   memcregs [BASE]      (BASE in hex: another block, 0x50F0E000 if none)
 *
 * Then MEMCjr's first 16 registers whole: they're 6 bits wide, a 12-bit
 * value's upper half in the holding register (+0x7C) -- which a register's
 * read fills with its upper bits, as the 575's ROM reads them (ROM $A05F0:
 * the register, then +0x7C).
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	unsigned long base = argc > 1 ? strtoul(argv[1], NULL, 16) : 0x50F0E000UL;
	int fd = open("/dev/mem", O_RDONLY | O_SYNC), i;
	volatile unsigned int *r;
	char *m;

	if (fd < 0) {
		perror("/dev/mem");
		return 1;
	}
	m = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, base & ~4095UL);
	if (m == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	r = (volatile unsigned int *)(m + (base & 4095));
	printf("MEMCjr at %08lx:\n", base);
	for (i = 0; i < 64; i++)
		printf("%s%08x%s", i % 8 ? " " : "", r[i], i % 8 == 7 ? "\n" : "");
	if (base == 0x50F0E000UL) {
		printf("12-bit, +0 to +0x3C:\n");
		for (i = 0; i < 16; i++) {
			unsigned int v = r[i], h = r[31];

			printf("%s%03x%s", i % 8 ? " " : "", (h & 0x3F) << 6 | (v & 0x3F), i % 8 == 7 ? "\n" : "");
		}
	}
	return 0;
}
