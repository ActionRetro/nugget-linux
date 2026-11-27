/*
 * floppysaver: low-level format a floppy, set its bad sectors aside, and
 * make it a Mac (HFS) disk that Mac OS reads too. 800K or 400K.
 *
 *   floppysaver [-4 | -8] [-n NAME] [-y] [DRIVE]
 *
 * DRIVE 0 is the internal drive, 1 the external; what isn't given is asked
 * for. -y: don't ask before erasing.
 *
 * Formatting: every track side written with zeros. The driver formats as
 * it writes (sync, headers, data) and reads each track side back to check
 * it, so a write that fails is a track with bad sectors: those are read
 * one at a time to find which. libhfs then makes the volume with them in
 * its bad-block file, as Apple's Disk Initialization did: Mac OS never puts
 * anything there. Bad sectors at the very start (boot blocks, the volume's
 * header and bitmap) or the spare header near the end can't be set aside:
 * such a disk can't be used.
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
#include "hfs.h"

/* the Mac Plus driver's (arch/m68k/68000/macplus/floppy.c) */
#define MACFD_STATUS	_IOR(2, 0x60, int)
#define MACFD_SETSIDES	_IOW(2, 0x62, int)

#define TRACKS		80
#define MAXBAD		200

static char dev[16];
static int drive = -1, sides, yes;
static char name[28];
static unsigned long bad[MAXBAD];
static int nbad;

static const char *drive_name(int d)
{
	return d ? "the external drive" : "the internal drive";
}

static int nsect(int track)
{
	return 12 - track / 16;
}

/* the first block of a track side */
static unsigned long block_of(int track, int side)
{
	unsigned long b = 0;
	int z;

	for (z = 0; z < track / 16; z++)
		b += 16 * sides * nsect(z * 16);
	return b + (track % 16) * sides * nsect(track) + side * nsect(track);
}

/* a line from the keyboard, without its newline ("" at end of input) */
static char *ask(const char *q, char *buf, int n)
{
	char *e;

	fputs(q, stdout);
	fflush(stdout);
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

/* ---- the desktop's file manager: let go of the drive (and back) ---- */

static int tell_desktop(char c)
{
	char line[40], ans[40], r[64];
	int fd = open("/tmp/.nxfiles", O_WRONLY | O_NONBLOCK), afd = -1, n;

	if (fd < 0)
		return 0;		/* no desktop */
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
	return 1;
}

/* ---- formatting ---- */

static int add_bad(unsigned long b)
{
	if (nbad >= MAXBAD)
		return -1;
	bad[nbad++] = b;
	return 0;
}

/*
 * Format every track side; note the bad sectors. 0, or -1 (and why
 * printed) if the disk can't be formatted at all.
 */
static int format_disk(void)
{
	static char zero[12 * 512], one[512];
	int fd, t, s, k, st = 0;

	fd = open(dev, O_RDWR);
	if (fd < 0) {
		printf("%s: %s\n", dev, strerror(errno));
		return -1;
	}
	if (ioctl(fd, MACFD_STATUS, &st) == 0 && (st & 2)) {
		printf("The disk is locked: slide its tab to cover the hole, then try again.\n");
		close(fd);
		return -1;
	}
	if (ioctl(fd, MACFD_SETSIDES, sides) < 0) {
		printf("This floppy driver can't format %s disks.\n", sides == 1 ? "400K" : "800K");
		close(fd);
		return -1;
	}
	nbad = 0;
	for (t = 0; t < TRACKS; t++)
		for (s = 0; s < sides; s++) {
			unsigned long b = block_of(t, s);
			int n = nsect(t) * 512;

			if (s == 0) {
				printf("\rFormatting: track %d of %d ", t + 1, TRACKS);
				if (nbad)
					printf("(%d bad sector%s) ", nbad, nbad == 1 ? "" : "s");
			}
			if (lseek(fd, b * 512, SEEK_SET) == (off_t)(b * 512) &&
			    write(fd, zero, n) == n)
				continue;
			if (errno == EROFS) {
				printf("\nThe disk is locked: slide its tab to cover the hole, "
				       "then try again.\n");
				close(fd);
				return -1;
			}
			/* which sectors of it? one at a time */
			for (k = 0; k < nsect(t); k++)
				if (lseek(fd, (b + k) * 512, SEEK_SET) != (off_t)((b + k) * 512) ||
				    read(fd, one, 512) != 512)
					if (add_bad(b + k) < 0) {
						printf("\nToo many bad sectors: this disk can't "
						       "be saved.\n");
						close(fd);
						return -1;
					}
		}
	printf("\n");
	/* testing (MAME's disks don't go bad): FLOPPYSAVER_TEST_BAD="b,b,..."
	 * blocks counted bad as if they hadn't read */
	if (getenv("FLOPPYSAVER_TEST_BAD")) {
		char *p = getenv("FLOPPYSAVER_TEST_BAD");

		while (*p) {
			add_bad(strtoul(p, &p, 10));
			while (*p == ',')
				p++;
		}
	}
	if (fsync(fd) < 0 && errno == EIO)
		printf("(the last track didn't write cleanly)\n");
	close(fd);
	return 0;
}

static int run(void)
{
	char b[64];
	int fd, st, ok;

	snprintf(dev, sizeof(dev), "/dev/fd%d", drive);
	/* the disk in */
	fd = open(dev, O_RDONLY | O_NONBLOCK);
	st = 0;
	if (fd >= 0) {
		ioctl(fd, MACFD_STATUS, &st);
		close(fd);
	}
	if (!(st & 1)) {
		printf("Insert the disk to format in %s.\n", drive_name(drive));
		do {
			sleep(1);
			fd = open(dev, O_RDONLY | O_NONBLOCK);
			st = 0;
			if (fd >= 0) {
				ioctl(fd, MACFD_STATUS, &st);
				close(fd);
			}
		} while (!(st & 1));
	}
	if (!sides) {
		ask("800K (double-sided) or 400K (single-sided)? [800] ", b, sizeof(b));
		sides = b[0] == '4' ? 1 : 2;
	}
	while (!name[0]) {
		ask("Name for the disk [Untitled]: ", b, sizeof(b));
		if (!b[0])
			strcpy(b, "Untitled");
		if (strlen(b) > 27 || strchr(b, ':'))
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
	ok = format_disk() == 0;
	if (ok) {
		printf("Making the Mac volume \"%s\"...\n", name);
		hfs_error = NULL;
		errno = 0;
		if (hfs_format(dev, 0, 0, name, nbad, bad) < 0) {
			printf("It couldn't be made a Mac disk: %s%s%s.\n",
			       hfs_error ? hfs_error : "", hfs_error && errno ? ": " : "",
			       errno ? strerror(errno) : "");
			if (hfs_error && strstr(hfs_error, "critical"))
				printf("(The bad sectors are where the volume's own records go.)\n");
			ok = 0;
		} else if (nbad)
			printf("Done: \"%s\", %s, %d bad sector%s set aside.\n", name,
			       sides == 1 ? "400K" : "800K", nbad, nbad == 1 ? "" : "s");
		else
			printf("Done: \"%s\", %s, no bad sectors.\n", name,
			       sides == 1 ? "400K" : "800K");
	}
	tell_desktop('M');
	return ok ? 0 : 1;
}

/*
 * Started by the desktop (Apps): nxterm runs us as its program and closes
 * its window when we end, so the last words would go unread.
 */
static void done(int r)
{
	char p[32], st[64], b[8];
	int fd, n;

	snprintf(p, sizeof(p), "/proc/%d/stat", (int)getppid());
	if ((fd = open(p, O_RDONLY)) >= 0) {
		n = read(fd, st, sizeof(st) - 1);
		close(fd);
		st[n > 0 ? n : 0] = 0;
		if (strstr(st, "(nxterm)")) {
			fputs("Press Return to close this window.", stdout);
			if (!fgets(b, sizeof(b), stdin))
				b[0] = 0;
		}
	}
	exit(r);
}

static void usage(void)
{
	printf("usage: floppysaver [-4 | -8] [-n NAME] [-y] [DRIVE]\n"
	       "Low-level formats a floppy, sets its bad sectors aside and makes it\n"
	       "a Mac disk. -4: 400K (single-sided), -8: 800K. DRIVE: 0 internal,\n"
	       "1 external. -y: don't ask before erasing.\n");
	exit(1);
}

int main(int argc, char **argv)
{
	int i, r, have[2], given_sides, given_name;

	setvbuf(stdout, NULL, _IONBF, 0);
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-4"))
			sides = 1;
		else if (!strcmp(argv[i], "-8"))
			sides = 2;
		else if (!strcmp(argv[i], "-y"))
			yes = 1;
		else if (!strcmp(argv[i], "-n") && i + 1 < argc) {
			if (strlen(argv[++i]) > 27 || strchr(argv[i], ':')) {
				printf("A disk's name is at most 27 characters, without \":\".\n");
				return 1;
			}
			strcpy(name, argv[i]);
		} else if ((argv[i][0] == '0' || argv[i][0] == '1') && !argv[i][1])
			drive = argv[i][0] - '0';
		else
			usage();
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
	printf("Floppy Saver: formats a floppy in %s as a Mac disk.\n", drive_name(drive));
	given_sides = sides;
	given_name = name[0] != 0;
	for (;;) {
		r = run();
		if (yes || !yes_no("Format another disk? (y/n) "))
			done(r);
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
