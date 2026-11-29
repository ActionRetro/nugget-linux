/*
 * The desktop's clipboard: a text file on the RAM disk, /tmp/.clipboard,
 * as NugEdit has always kept it (Unix lines). Copy writes it, Paste reads
 * it; any program can, with no help from the server.
 */
#ifndef CLIP_H
#define CLIP_H
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>

#define CLIP_FILE	"/tmp/.clipboard"

/* the text s (n bytes) onto the clipboard: 0, else -1 */
static int clip_put(const char *s, int n)
{
	int fd = open(CLIP_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644), ok;

	if (fd < 0)
		return -1;
	ok = write(fd, s, n) == n;
	if (close(fd) < 0 || !ok) {
		unlink(CLIP_FILE);
		return -1;
	}
	return 0;
}

/* what's on the clipboard, at most max bytes, NUL-ended (malloc'd: free
 * it), its length in *n; NULL if it's empty */
static char *clip_get(int max, int *n)
{
	int fd = open(CLIP_FILE, O_RDONLY), got = 0, r;
	char *s;

	*n = 0;
	if (fd < 0)
		return NULL;
	if (!(s = malloc(max + 1))) {
		close(fd);
		return NULL;
	}
	while (got < max && (r = read(fd, s + got, max - got)) > 0)
		got += r;
	close(fd);
	if (!got) {
		free(s);
		return NULL;
	}
	s[got] = 0;
	*n = got;
	return s;
}
#endif
