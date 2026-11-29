/*
 * Mac floppies, through the file manager (nxfiles: only it uses libhfs).
 * A request is a line on its FIFO; the file it reads or writes is
 * fmc_data; its answer comes on our own FIFO. See nxfiles.c's protocol
 * comment. (FrogSurf has its own copy of this, for its bookmarks.)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/select.h>
#include "fmclient.h"

#define FM_FIFO	"/tmp/.nxfiles"

char fmc_data[32], fmc_why[128];
int fmc_vn, fmc_drive[2], fmc_locked[2];
char fmc_name[2][32];
static char ans[40];
static int ans_fd = -1;

/* C for drive and path (NULL: none): 0 done, else 1 and fmc_why says why */
int fmc_ask(char c, int drive, const char *path)
{
	char line[160], r[200], *q;
	int fd, n, got = 0;

	if (!fmc_data[0]) {
		sprintf(fmc_data, "/tmp/.nugedit-%d", (int)getpid());
		sprintf(ans, "/tmp/.nugedit-%d.r", (int)getpid());
	}
	if (ans_fd < 0) {
		unlink(ans);
		if (mkfifo(ans, 0600) == 0)
			ans_fd = open(ans, O_RDWR | O_NONBLOCK);
	}
	fd = open(FM_FIFO, O_WRONLY | O_NONBLOCK);
	if (fd < 0 || ans_fd < 0) {
		if (fd >= 0)
			close(fd);
		snprintf(fmc_why, sizeof(fmc_why), "Floppies can be used only with the desktop running.");
		return 1;
	}
	while (read(ans_fd, r, sizeof(r)) > 0)	/* (an old, late answer) */
		;
	if (path)
		n = snprintf(line, sizeof(line), "%c\t%d\t%d\t%s\n", c, (int)getpid(), drive, path);
	else
		n = snprintf(line, sizeof(line), "%c\t%d\n", c, (int)getpid());
	write(fd, line, n);
	close(fd);
	for (;;) {
		fd_set fs;
		struct timeval tv = { 120, 0 };

		FD_ZERO(&fs);
		FD_SET(ans_fd, &fs);
		if (select(ans_fd + 1, &fs, NULL, NULL, &tv) <= 0) {
			snprintf(fmc_why, sizeof(fmc_why), "The file manager didn't answer.");
			return 1;
		}
		n = read(ans_fd, r + got, sizeof(r) - 1 - got);
		if (n > 0)
			got += n;
		r[got] = 0;
		if (strchr(r, '\n') || got >= (int)sizeof(r) - 1)
			break;
	}
	if ((q = strchr(r, '\n')))
		*q = 0;
	if (r[0] == '0')
		return 0;
	snprintf(fmc_why, sizeof(fmc_why), "%s", r + 1);
	while ((q = strstr(fmc_why, "\\n"))) {	/* (its line breaks, written out) */
		*q = ' ';
		memmove(q + 1, q + 2, strlen(q + 2) + 1);
	}
	return 1;
}

/* fmc_data's lines, each to fn; the file goes */
void fmc_lines(void (*fn)(char *))
{
	char line[160];
	FILE *f = fopen(fmc_data, "r");

	if (f) {
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\r\n")] = 0;
			if (line[0])
				fn(line);
		}
		fclose(f);
	}
	unlink(fmc_data);
}

static void vol_line(char *l)
{
	char *a = strchr(l, '\t'), *b = a ? strchr(a + 1, '\t') : NULL;

	if (!b || fmc_vn >= 2)
		return;
	fmc_drive[fmc_vn] = atoi(l);
	fmc_locked[fmc_vn] = atoi(a + 1);
	snprintf(fmc_name[fmc_vn], sizeof(fmc_name[0]), "%s", b + 1);
	fmc_vn++;
}

/* the Mac disks in the drives (fmc_vn of them): 0, else 1 (fmc_why) */
int fmc_vols(void)
{
	fmc_vn = 0;
	if (fmc_ask('V', 0, NULL))
		return 1;
	fmc_lines(vol_line);
	if (!fmc_vn) {
		snprintf(fmc_why, sizeof(fmc_why), "There's no Mac disk in a drive.");
		return 1;
	}
	return 0;
}

/* FOLDER:FILE from the first disk that has it, into fmc_data: its disk's
 * index, -1 none (call fmc_vols first) */
int fmc_get(const char *folder, const char *file)
{
	char path[100];
	int i;

	for (i = 0; i < fmc_vn; i++) {
		snprintf(path, sizeof(path), "%s:%s:%s", fmc_name[i], folder, file);
		if (fmc_ask('G', fmc_drive[i], path) == 0)
			return i;
	}
	return -1;
}

/* fmc_data to FOLDER:FILE on disk i (-1: the first not locked), the folder
 * made if need be: 0 done, else 1 (fmc_why) */
int fmc_put(int i, const char *folder, const char *file)
{
	char path[100];

	if (i < 0)
		for (i = 0; i < fmc_vn && fmc_locked[i]; i++)
			;
	if (i >= fmc_vn) {
		snprintf(fmc_why, sizeof(fmc_why), "The Mac disk \"%s\" is locked.", fmc_name[0]);
		unlink(fmc_data);
		return 1;
	}
	snprintf(path, sizeof(path), "%s:%s", fmc_name[i], folder);
	if (fmc_ask('D', fmc_drive[i], path) == 0) {
		snprintf(path, sizeof(path), "%s:%s:%s", fmc_name[i], folder, file);
		if (fmc_ask('P', fmc_drive[i], path) == 0) {
			unlink(fmc_data);
			snprintf(fmc_why, sizeof(fmc_why), "%s", fmc_name[i]);
			return 0;
		}
	}
	unlink(fmc_data);
	return 1;
}

/* our answer FIFO goes when we do */
void fmc_cleanup(void)
{
	if (ans[0])
		unlink(ans);
}
