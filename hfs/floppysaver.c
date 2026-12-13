/*
 * floppysaver: low-level format a floppy, set its bad sectors aside, and
 * make it a Mac (HFS) disk that Mac OS reads too. 800K or 400K. (An
 * applet of hfsutil, sharing its libhfs; the work is fsave.c's, which the
 * desktop's file manager has too: the FloppySaver app.)
 *
 *   floppysaver [-4 | -8] [-n NAME] [-y] [DRIVE]
 *
 * DRIVE 0 is the internal drive, 1 the external; what isn't given is asked
 * for. -y: don't ask before erasing. -m (with -y, a size, a name and a
 * drive): for the desktop's Floppy Saver (nugdesk), which runs us as its
 * helper: a line for each thing, "t TRACK NBAD" as each track starts,
 * "m" while the Mac volume's made, "h HOW" (the time, the retries), then
 * "d NBAD" done, or "e WHY".
 *
 * With the desktop running, its file manager has the disk mounted and
 * checks the drives every 2 s: it's asked to let go of the drive meanwhile
 * (nxfiles.c, "NugEdit's floppy requests": U and M).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <linux/fd.h>
#include "fsave.h"

#define MACFD_STATUS	_IOR(2, 0x60, int)
/* the driver's read details (floppy.c, struct macfd_rstats), and its wait
 * after a seek */
struct rstats {
	int passes, fresh, fresh_bad, later_bad, missed, badhdr, gcr, sum, trailer;
	int gcr_at[4];
	unsigned int waited, copied;
	int settle_ms;
};
#define MACFD_RSTATS	_IOR(2, 0x64, struct rstats)
#define MACFD_SETTLE	_IOW(2, 0x65, int)

static char dev[16];
static int drive = -1, sides, yes, check, settle = -1, machine;
static char name[28];
static struct fsave *fsp;	/* (malloc'd: bss counts towards the block a
				 * program needs in one piece; see fsave.c) */

static const char *drive_name(int d)
{
	return d ? "the external drive" : "the internal drive";
}

/* a line from the keyboard, without its newline */
static char *ask(const char *q, char *buf, int n)
{
	char *e;

	fputs(q, stdout);
	if (!fgets(buf, n, stdin)) {
		putchar('\n');
		exit(1);
	}
	if ((e = strchr(buf, '\n')))
		*e = 0;
	return buf;
}

static int yes_no(const char *q)
{
	char b[16];

	for (;;) {
		ask(q, b, sizeof(b));
		if (tolower((unsigned char)b[0]) == 'y')
			return 1;
		if (tolower((unsigned char)b[0]) == 'n')
			return 0;
	}
}

/* the desktop's file manager: let go of the drive (U), look again (M) */
static void tell_desktop(char c)
{
	char line[40], ans[40], r[64];
	int fd = open("/tmp/.nxfiles", O_WRONLY | O_NONBLOCK), afd = -1, n;

	if (fd < 0)
		return;			/* no desktop */
	snprintf(ans, sizeof(ans), "/tmp/.nugedit-%d.r", (int)getpid());
	if (c == 'U') {
		unlink(ans);
		if (mkfifo(ans, 0600) == 0)
			afd = open(ans, O_RDWR | O_NONBLOCK);
	}
	n = snprintf(line, sizeof(line), "%c\t%d\t%d\n", c, (int)getpid(), drive);
	write(fd, line, n);
	close(fd);
	if (afd >= 0) {			/* its answer: the disk is let go */
		fd_set s;
		struct timeval tv = { 30, 0 };

		FD_ZERO(&s);
		FD_SET(afd, &s);
		if (select(afd + 1, &s, NULL, NULL, &tv) > 0)
			read(afd, r, sizeof(r));
		close(afd);
		unlink(ans);
	}
}

static int disk_in(void)
{
	int fd = open(dev, O_RDONLY | O_NONBLOCK), st = 0;

	if (fd >= 0) {
		ioctl(fd, MACFD_STATUS, &st);
		close(fd);
	}
	return st & 1;
}

static void progress(struct fsave *f, int t)
{
	if (machine) {
		printf("t %d %d\n", t, f->nbad);
		return;
	}
	printf("\r%s: track %d of %d ", check ? "Reading" : "Formatting", t + 1, FSAVE_TRACKS);
	if (f->nbad)
		printf("(%d bad sector%s) ", f->nbad, f->nbad == 1 ? "" : "s");
}

/* -c: read the whole disk, write nothing, and say how it went */
static int rstats(struct rstats *r)
{
	int fd = open(dev, O_RDONLY | O_NONBLOCK), ok;

	memset(r, 0, sizeof(*r));
	if (fd < 0)
		return 0;
	ok = ioctl(fd, MACFD_RSTATS, r) == 0;
	close(fd);
	return ok;
}

static int run_check(void)
{
	char how[80];
	int k, fd;
	struct rstats a, b;

	if (settle >= 0 && (fd = open(dev, O_RDONLY | O_NONBLOCK)) >= 0) {
		ioctl(fd, MACFD_SETTLE, settle);
		close(fd);
	}
	rstats(&a);
	fsp->progress = progress;
	if (fsave_check(fsp, dev) < 0) {
		printf("%s\n", fsp->why);
		return 1;
	}
	fsave_how(fsp, dev, how, sizeof(how));
	printf("\nChecked: %s, %s.\n", fsp->sides == 1 ? "400K" : "800K", how);
	if (rstats(&b)) {
		unsigned int cp = b.copied - a.copied, w = b.waited - a.waited;

		printf("Passes %d: after a seek %d (%d short), later %d short.\n"
		       "Short by: %d not found, %d bad header, %d not GCR (by quarter %d %d %d %d),\n"
		       "  %d checksum, %d trailer. Settle %d ms. Spare polls a byte: %u.%02u\n",
		       b.passes - a.passes, b.fresh - a.fresh, b.fresh_bad - a.fresh_bad,
		       b.later_bad - a.later_bad, b.missed - a.missed, b.badhdr - a.badhdr,
		       b.gcr - a.gcr, b.gcr_at[0] - a.gcr_at[0], b.gcr_at[1] - a.gcr_at[1],
		       b.gcr_at[2] - a.gcr_at[2], b.gcr_at[3] - a.gcr_at[3], b.sum - a.sum,
		       b.trailer - a.trailer, b.settle_ms,
		       cp ? w / cp : 0, cp ? (unsigned int)((unsigned long long)w * 100 / cp % 100) : 0);
	}
	if (!fsp->nbad)
		printf("Every sector read.\n");
	else {
		printf("%d sector%s wouldn't read:", fsp->nbad, fsp->nbad == 1 ? "" : "s");
		for (k = 0; k < fsp->nbad && k < 40; k++)
			printf(" %lu", fsp->bad[k]);
		printf("%s\n", fsp->nbad > 40 ? " ..." : "");
	}
	return fsp->nbad ? 1 : 0;
}

static int run(void)
{
	char b[64];
	int ok;

	if (!disk_in()) {
		printf("Insert the disk to %s in %s.\n", check ? "check" : "format",
		       drive_name(drive));
		do
			sleep(1);
		while (!disk_in());
	}
	if (check)
		return run_check();
	if (!sides) {
		ask("800K (double-sided) or 400K (single-sided)? [800] ", b, sizeof(b));
		sides = b[0] == '4' ? 1 : 2;
	}
	while (!name[0]) {
		ask("Name for the disk [Untitled]: ", b, sizeof(b));
		if (!b[0])
			strcpy(b, "Untitled");
		if (!fsave_name_ok(b))
			printf("A disk's name is at most 27 characters, without \":\".\n");
		else
			strcpy(name, b);
	}
	if (!yes) {
		snprintf(b, sizeof(b), "Everything on the disk in %s will be erased. Go on? (y/n) ",
			 drive_name(drive));
		if (!yes_no(b))
			return 1;
	}

	tell_desktop('U');
	fsp->sides = sides;
	fsp->progress = progress;
	ok = fsave_format(fsp, dev) == 0;
	if (!machine)
		printf("\n");
	if (ok) {
		printf(machine ? "m\n" : "Making the Mac volume \"%s\"...\n", name);
		ok = fsave_make(fsp, dev, name) == 0;
	}
	{
		char how[80];

		fsave_how(fsp, dev, how, sizeof(how));
		printf(machine ? "h %s\n" : "(%s)\n", how);
	}
	if (machine) {
		if (ok)
			printf("d %d\n", fsp->nbad);
		else
			printf("e %s\n", fsp->why);
	} else if (!ok)
		printf("%s\n", fsp->why);
	else if (fsp->nbad)
		printf("Done: \"%s\", %s, %d bad sector%s set aside.\n", name,
		       sides == 1 ? "400K" : "800K", fsp->nbad, fsp->nbad == 1 ? "" : "s");
	else
		printf("Done: \"%s\", %s, no bad sectors.\n", name, sides == 1 ? "400K" : "800K");
	tell_desktop('M');
	return ok ? 0 : 1;
}

static int usage(void)
{
	printf("usage: floppysaver [-4 | -8] [-n NAME] [-y] [DRIVE]\n"
	       "       floppysaver -c [-s MS] [DRIVE]   (check: read it all, write\n"
	       "       nothing; -s: wait MS ms after each seek from now on)\n"
	       "Low-level formats a floppy, sets its bad sectors aside and makes it\n"
	       "a Mac disk. -4: 400K (single-sided), -8: 800K. DRIVE: 0 internal,\n"
	       "1 external. -y: don't ask before erasing.\n");
	return 1;
}

int floppysaver_main(int argc, char *argv[])
{
	int i, r, have[2], given_sides, given_name;

	setvbuf(stdout, NULL, _IONBF, 0);
	fsp = calloc(1, sizeof(*fsp));
	if (!fsp) {
		printf("Out of memory.\n");
		return 1;
	}
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-4"))
			sides = 1;
		else if (!strcmp(argv[i], "-8"))
			sides = 2;
		else if (!strcmp(argv[i], "-y"))
			yes = 1;
		else if (!strcmp(argv[i], "-m"))
			machine = yes = 1;
		else if (!strcmp(argv[i], "-c"))
			check = yes = 1;
		else if (!strcmp(argv[i], "-s") && i + 1 < argc)
			settle = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-n") && i + 1 < argc) {
			if (!fsave_name_ok(argv[++i])) {
				printf("A disk's name is at most 27 characters, without \":\".\n");
				return 1;
			}
			strcpy(name, argv[i]);
		} else if ((argv[i][0] == '0' || argv[i][0] == '1') && !argv[i][1])
			drive = argv[i][0] - '0';
		else
			return usage();
	}
	for (i = 0; i < 2; i++) {
		char d[16];

		snprintf(d, sizeof(d), "/dev/fd%d", i);
		have[i] = access(d, F_OK) == 0;
	}
	if (drive >= 0 && !have[drive]) {
		printf("There's no %s.\n", drive ? "external drive" : "internal drive");
		return 1;
	}
	if (drive < 0) {
		if (have[0] && have[1]) {
			char b[16];

			do
				ask("Which drive? 0) internal  1) external: ", b, sizeof(b));
			while ((b[0] != '0' && b[0] != '1') || b[1]);
			drive = b[0] - '0';
		} else if (have[0] || have[1])
			drive = have[1] && !have[0];
		else {
			printf("No floppy drives.\n");
			return 1;
		}
	}
	snprintf(dev, sizeof(dev), "/dev/fd%d", drive);
	if (machine)
		;
	else if (check)
		printf("Floppy Saver: checking the disk in %s (nothing is written).\n",
		       drive_name(drive));
	else
		printf("Floppy Saver: formats a floppy in %s as a Mac disk.\n", drive_name(drive));
	given_sides = sides;
	given_name = name[0] != 0;
	for (;;) {
		r = run();
		if (yes || !yes_no("Format another disk? (y/n) "))
			return r;
		/* the next disk: out with this one */
		i = open(dev, O_RDONLY | O_NONBLOCK);
		if (i >= 0) {
			ioctl(i, FDEJECT, 0);
			close(i);
		}
		sides = given_sides;
		if (!given_name)
			name[0] = 0;
	}
}
