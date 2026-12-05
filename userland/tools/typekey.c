/* typekey: types TEXT into this terminal (TIOCSTI: as if from its keyboard),
 * a character every 2 seconds, and at each, inverts the screen's top-right
 * byte -- a mark, to time how long the desktop takes to show a key (MAME,
 * MACPLUS_SHOTS_FAST: from the frame with the mark to the frame with the
 * character). The desktop's server reads its keys from the terminal it was
 * started from.
 *   typekey TEXT [DELAY]      (DELAY: seconds first, 0 by default)
 * TYPEKEY_PIPE set: each character written to stdout instead (a pipe to
 * the desktop: typekey ... | nugdesk), for when TIOCSTI can't reach it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

int main(int argc, char **argv)
{
	int fb = open("/dev/fb0", O_RDWR);
	unsigned char *scr;
	const char *s;

	if (argc < 2 || fb < 0)
		return 1;
	scr = mmap(NULL, 512 / 8 * 342, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
	if (scr == MAP_FAILED)
		return 1;
	if (argc > 2)
		sleep(atoi(argv[2]));
	for (s = argv[1]; *s; s++) {
		scr[63] ^= 0xff;			/* the mark */
		if (getenv("TYPEKEY_PIPE"))
			write(1, s, 1);
		else if (ioctl(0, TIOCSTI, s) < 0)
			perror("TIOCSTI");
		sleep(2);
	}
	return 0;
}
