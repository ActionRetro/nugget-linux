/* (test/oom.sh) memhog N: N KB in 4 KB blocks (each touched), then holds
 * them; says how many it got */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>

int main(int argc, char **argv)
{
	int n = argc > 1 ? atoi(argv[1]) / 4 : 64, i;

	for (i = 0; i < n; i++) {
		char *p = malloc(4000);

		if (!p)
			break;
		memset(p, i, 4000);
	}
	printf("memhog: %d KB\n", i * 4);
	fflush(stdout);
	pause();
	return 0;
}
