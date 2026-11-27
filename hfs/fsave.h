/*
 * fsave: Floppy Saver's work, shared by the floppysaver command (an
 * hfsutil applet: floppysaver.c) and the desktop's file manager
 * (nxfiles, run as the FloppySaver app): low-level format a floppy in the
 * Mac Plus driver,
 * find its bad sectors, and make it an HFS volume with them set aside.
 */
#ifndef FSAVE_H
#define FSAVE_H

#define FSAVE_TRACKS	80
#define FSAVE_MAXBAD	200

struct fsave {
	int sides;			/* 2: 800K, 1: 400K */
	unsigned long bad[FSAVE_MAXBAD];
	int nbad;
	char why[120];			/* what went wrong */
	/* called before each track (0..79), if set */
	void (*progress)(struct fsave *f, int track);
	void *ctx;
};

/* every track side formatted, bad sectors noted: 0, or -1 (f->why) */
int fsave_format(struct fsave *f, const char *dev);
/* the HFS volume, with the bad sectors set aside: 0, or -1 (f->why) */
int fsave_make(struct fsave *f, const char *dev, const char *name);
/* a name a volume can have: at most 27 characters, no ':' */
int fsave_name_ok(const char *name);

#endif
