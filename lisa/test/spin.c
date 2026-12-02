/* spin N: N turns of a loop of 18 cycles (subq.l 8, bne.s 10): at 5 MHz,
 * 1000000 in 3.6 s (test/exectime.sh: how much of the CPU a program gets) */
#include <stdlib.h>

int main(int argc, char **argv)
{
	long n = argc > 1 ? atol(argv[1]) : 1000000;

	__asm__ __volatile__("move.l %0,%%d0\n1:\tsubq.l #1,%%d0\n\tbne.s 1b" : : "g"(n) : "d0");
	return 0;
}
