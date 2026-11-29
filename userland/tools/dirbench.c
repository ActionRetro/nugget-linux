/* dirbench: how long reading a directory and looking at its entries take
 * (what ls does before it prints):  dirbench [DIR]
 *   readdir: all names; lstat: each, twice (the second from the dcache);
 *   stat: each (a link's target too). Milliseconds.
 */
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <stdlib.h>

static char names[200][32];

static long ms(void)
{
	struct timeval t;

	gettimeofday(&t, NULL);
	return t.tv_sec * 1000L + t.tv_usec / 1000;
}

int main(int argc, char **argv)
{
	struct stat st;
	struct dirent *de;
	DIR *d;
	long t;
	int n = 0, i, k;

	if (argc > 2) {			/* dirbench X N: N lstat("/"), to profile */
		for (i = atoi(argv[2]); i > 0; i--)
			lstat("/", &st);
		return 0;
	}
	if (chdir(argc > 1 ? argv[1] : "/bin") < 0)
		return 1;
	t = ms();
	d = opendir(".");
	while (d && (de = readdir(d)) && n < 200)
		snprintf(names[n++], sizeof(names[0]), "%s", de->d_name);
	if (d)
		closedir(d);
	printf("readdir %d names: %ld ms\n", n, ms() - t);
	for (k = 0; k < 2; k++) {
		t = ms();
		for (i = 0; i < n; i++)
			lstat(names[i], &st);
		printf("lstat each (%s): %ld ms\n", k ? "again" : "first", ms() - t);
	}
	t = ms();
	for (i = 0; i < n; i++)
		stat(names[i], &st);
	printf("stat each: %ld ms\n", ms() - t);
	t = ms();
	for (i = 0; i < 200; i++)
		getppid();
	printf("200 getppid: %ld ms\n", ms() - t);
	t = ms();
	for (i = 0; i < 200; i++)
		lstat("/", &st);
	printf("200 lstat /: %ld ms\n", ms() - t);
	return 0;
}
