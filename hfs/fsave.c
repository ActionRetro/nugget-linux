/*
 * fsave: Floppy Saver's work (see fsave.h).
 *
 * Formatting: every track side written with zeros. The driver formats as
 * it writes (sync, headers, data) and reads each track side back to check
 * it, so a write that fails is a track with bad sectors: those are read
 * one at a time to find which (the driver keeps the ones that read). libhfs
 * then makes the volume with them in its bad-block file, as Apple's Disk
 * Initialization did: Mac OS never puts anything there. Bad sectors at the
 * very start (boot blocks, the volume's header and bitmap) or the spare
 * header near the end can't be set aside: such a disk can't be used.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/ioctl.h>
#include "hfs.h"
#include "fsave.h"
#include "macfd.h"

/* the Mac Plus driver's (arch/m68k/68000/macplus/floppy.c) */
#define MACFD_SIDES	_IOR(2, 0x61, int)
#define MACFD_SETSIDES	_IOW(2, 0x62, int)
/* write errors, verify failures, read retries, unreadable sectors */
#define MACFD_STATS	_IOR(2, 0x63, int[7])

static const char locked[] = "The disk is locked: slide its tab to cover the hole.";

const char *fsave_size_name(const struct fsave *f)
{
	return f->hd ? "1.44 MB" : f->sides == 1 ? "400K" : "800K";
}

int fsave_is_hd(const char *dev)
{
	int fd = open(dev, O_RDONLY);
	int hd = fd >= 0 && macfd_size(fd) == MACFD_HD_SIZE;

	if (fd >= 0)
		close(fd);
	return hd;
}

static int nsect(const struct fsave *f, int track)
{
	return f->hd ? 18 : 12 - track / 16;
}

/* the first block of a track side */
static unsigned long block_of(const struct fsave *f, int track, int side)
{
	unsigned long b = 0;
	int z;

	if (f->hd)
		return (2 * track + side) * 18;
	for (z = 0; z < track / 16; z++)
		b += 16 * f->sides * nsect(f, z * 16);
	return b + (track % 16) * f->sides * nsect(f, track) + side * nsect(f, track);
}

/* fsave_format's work, on the open device */
static int format(struct fsave *f, int fd, char *zero, char *one)
{
	int t, s, k, st = 0;

	if (ioctl(fd, MACFD_STATUS, &st) == 0 && (st & 2)) {
		snprintf(f->why, sizeof(f->why), "%s", locked);
		return -1;
	}
	f->start = time(NULL);
	{
		int st[7];

		memset(st, 0, sizeof(st));
		ioctl(fd, MACFD_STATS, st);
		memcpy(f->stats0, st, sizeof(f->stats0));
	}
	f->hd = macfd_size(fd) == MACFD_HD_SIZE;
	if (f->hd)
		f->sides = 2;
	else if (ioctl(fd, MACFD_SETSIDES, f->sides) < 0) {
		snprintf(f->why, sizeof(f->why), "This floppy driver can't format %s disks.",
			 f->sides == 1 ? "400K" : "800K");
		return -1;
	}
	for (t = 0; t < FSAVE_TRACKS; t++) {
		if (f->progress)
			f->progress(f, t);
		for (s = 0; s < f->sides; s++) {
			unsigned long b = block_of(f, t, s);
			int ok;

			if (f->hd) {
				ok = ioctl(fd, MACFD_FORMAT_TRACK, t * 2 + s) == 0;
			} else {
				ok = lseek(fd, b * 512, SEEK_SET) == (off_t)(b * 512);
				for (k = 0; ok && k < nsect(f, t); k++)
					ok = write(fd, zero, 512) == 512;
			}
			if (ok)
				continue;
			if (errno == EROFS) {
				snprintf(f->why, sizeof(f->why), "%s", locked);
						return -1;
			}
			/* which sectors of it? one at a time */
			for (k = 0; k < nsect(f, t); k++) {
				if (lseek(fd, (b + k) * 512, SEEK_SET) == (off_t)((b + k) * 512) &&
				    read(fd, one, 512) == 512 && (!f->hd || !memcmp(one, zero, 512)))
					continue;
				if (f->nbad >= FSAVE_MAXBAD) {
					snprintf(f->why, sizeof(f->why),
						 "Too many bad sectors: this disk can't be saved.");
								return -1;
				}
				f->bad[f->nbad++] = b + k;
			}
		}
	}
	/* testing (MAME's disks don't go bad): FLOPPYSAVER_TEST_BAD="b,b,..."
	 * blocks counted bad as if they hadn't read */
	if (getenv("FLOPPYSAVER_TEST_BAD")) {
		char *p = getenv("FLOPPYSAVER_TEST_BAD");

		while (*p && f->nbad < FSAVE_MAXBAD) {
			f->bad[f->nbad++] = strtoul(p, &p, 10);
			while (*p == ',')
				p++;
		}
	}
	if (fsync(fd) < 0) {
		snprintf(f->why, sizeof(f->why), "Could not flush the disk: %s.", strerror(errno));
		return -1;
	}
	return 0;
}

int fsave_format(struct fsave *f, const char *dev)
{
	/* (a sector at a time: the driver writes the track side when it has
	 * all of it. On the heap, not static: a program's data, bss and
	 * stack come in one piece, rounded up to a power of two -- the file
	 * manager, run as FloppySaver or floppysaver, stays under 32 KB) */
	char *zero, *one;
	int fd, r;

	f->nbad = 0;
	f->why[0] = 0;
	zero = calloc(2, 512);
	if (!zero) {
		snprintf(f->why, sizeof(f->why), "Out of memory.");
		return -1;
	}
	one = zero + 512;
	fd = open(dev, O_RDWR);
	if (fd < 0) {
		snprintf(f->why, sizeof(f->why), "%s: %s", dev, strerror(errno));
		free(zero);
		return -1;
	}
	r = format(f, fd, zero, one);
	close(fd);
	free(zero);
	return r;
}

int fsave_check(struct fsave *f, const char *dev)
{
	char *one;
	int fd, t, s, k, st[7];

	f->nbad = 0;
	f->why[0] = 0;
	one = malloc(512);	/* (not static: see fsave_format) */
	if (!one) {
		snprintf(f->why, sizeof(f->why), "Out of memory.");
		return -1;
	}
	fd = open(dev, O_RDONLY);
	if (fd < 0) {
		snprintf(f->why, sizeof(f->why), "%s: %s", dev, strerror(errno));
		free(one);
		return -1;
	}
	f->start = time(NULL);
	memset(st, 0, sizeof(st));
	ioctl(fd, MACFD_STATS, st);
	memcpy(f->stats0, st, sizeof(f->stats0));
	f->sides = 2;
	f->hd = macfd_size(fd) == MACFD_HD_SIZE;
	if (!f->hd)
		ioctl(fd, MACFD_SIDES, &f->sides);
	for (t = 0; t < FSAVE_TRACKS; t++) {
		if (f->progress)
			f->progress(f, t);
		for (s = 0; s < f->sides; s++) {
			unsigned long b = block_of(f, t, s);

			for (k = 0; k < nsect(f, t); k++)
				if (lseek(fd, (b + k) * 512, SEEK_SET) != (off_t)((b + k) * 512) ||
				    read(fd, one, 512) != 512) {
					if (f->nbad < FSAVE_MAXBAD)
						f->bad[f->nbad++] = b + k;
				}
		}
	}
	close(fd);
	free(one);
	return 0;
}

/* the driver's last failure, as words ("track 41 side 1 wouldn't read
 * back right"), or "" */
static void last_failure(const char *dev, char *buf, int n)
{
	static const char *const how[4] = { "failed", "couldn't be written in time",
		"wouldn't read back right", "wouldn't read" };
	int st[7], fd = open(dev, O_RDONLY | O_NONBLOCK);

	buf[0] = 0;
	memset(st, 0, sizeof(st));
	if (fd < 0)
		return;
	if (ioctl(fd, MACFD_STATS, st) == 0 && st[4] >= 0 && st[6] >= 0 && st[6] <= 3)
		snprintf(buf, n, "track %d side %d %s", st[4], st[5], how[st[6]]);
	close(fd);
}

int fsave_make(struct fsave *f, const char *dev, const char *name)
{
	char where[64];

	hfs_error = NULL;
	errno = 0;
	if (hfs_format(dev, 0, 0, name, f->nbad, f->bad) == 0)
		return 0;
	if (hfs_error && strstr(hfs_error, "critical"))
		snprintf(f->why, sizeof(f->why), "Bad sectors where the Mac keeps the disk's "
			 "own records: this disk can't be used.");
	else if (errno == EIO && (last_failure(dev, where, sizeof(where)), where[0]))
		snprintf(f->why, sizeof(f->why), "Making the Mac volume failed: %s.", where);
	else
		snprintf(f->why, sizeof(f->why), "It couldn't be made a Mac disk: %s%s%s.",
			 hfs_error ? hfs_error : "", hfs_error && errno ? ": " : "",
			 errno ? strerror(errno) : "");
	return -1;
}

void fsave_how(struct fsave *f, const char *dev, char *buf, int n)
{
	int st[7] = { 0 }, fd = open(dev, O_RDONLY | O_NONBLOCK), k, w, r;
	long t = time(NULL) - f->start;

	memcpy(st, f->stats0, sizeof(f->stats0));	/* (no change, if no answer) */
	if (fd >= 0) {
		ioctl(fd, MACFD_STATS, st);
		close(fd);
	}
	for (k = 0; k < 4; k++)
		st[k] -= f->stats0[k];
	w = st[0] + st[1];		/* writes again */
	r = st[2];			/* reads again */
	k = snprintf(buf, n, "%ld min %ld s", t / 60, t % 60);
	if (w || r)
		snprintf(buf + k, n - k, "; the drive retried %d write%s, %d read%s", w,
			 w == 1 ? "" : "s", r, r == 1 ? "" : "s");
}

int fsave_name_ok(const char *name)
{
	return name[0] && strlen(name) <= 27 && !strchr(name, ':');
}
