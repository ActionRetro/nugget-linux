/*
 * demokeys (test/demo.sh): the console's keys from Serial B, for showing
 * the Lisa in MAME, whose Lisa keyboard gives a key each 1.5 s and makes
 * up keys of its own. The console's keyboard is turned off (KDSKBMODE
 * K_OFF: MAME's made-up keys go nowhere) and each byte from Serial B put
 * in the console's input (TIOCSTI) as if typed there -- the desktop and,
 * after it, the shell read it all as their own keys.
 */
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/kd.h>
#include <termios.h>

int main(void)
{
	int con = open("/dev/tty0", O_RDWR), ser = open("/dev/ttyS1", O_RDONLY | O_NOCTTY);
	unsigned char b[64];
	int n, i;

	if (con < 0 || ser < 0) {
		perror("demokeys");
		return 1;
	}
	ioctl(con, KDSKBMODE, K_OFF);
	while ((n = read(ser, b, sizeof(b))) > 0)
		for (i = 0; i < n; i++)
			ioctl(con, TIOCSTI, &b[i]);
	return 0;
}
