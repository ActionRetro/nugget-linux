/*
 * faulttest: make the CPU fault, to check that a user program gets a
 * signal instead of the kernel panicking.
 *   faulttest ill|div|addr|catch
 * catch: an illegal instruction with a SIGILL handler, which says so and
 * exits 0.
 */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void caught(int sig)
{
	static const char msg[] = "caught SIGILL\n";

	write(1, msg, sizeof(msg) - 1);
	_exit(0);
}

int main(int argc, char **argv)
{
	const char *what = argc > 1 ? argv[1] : "ill";
	volatile int zero = 0;

	if (!strcmp(what, "catch")) {
		signal(SIGILL, caught);
		what = "ill";
	}
	if (!strcmp(what, "ill"))
		__asm__ __volatile__(".word 0x4afc");		/* ILLEGAL */
	else if (!strcmp(what, "div"))		/* divide by zero trap */
		__asm__ __volatile__("moveq #0,%%d1\n\tdivu %%d1,%%d0" : : : "d0", "d1");
	else if (!strcmp(what, "addr"))		/* word access at an odd address */
		__asm__ __volatile__("move.w (%0),%%d0" : : "a"((char *)&zero + 1) : "d0");
	printf("no fault?\n");
	return 1;
}
