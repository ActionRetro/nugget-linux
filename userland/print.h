/* SPDX-License-Identifier: GPL-2.0 */
/* print's two halves: print.c, the file and the ImageWriter on a port;
 * airprint.c, a printer on the network. */
#ifndef PRINT_H
#define PRINT_H
#include <signal.h>

typedef unsigned char u8;

#define DOTS	576		/* a page's dots across: 8 inches at 72, a MacPaint row */
#define RB	(DOTS / 8)
#define ROWS	720		/* and down, pictures' */
#define COLS	80		/* a line of text */
#define AIR_LINES	(ROWS / 13)	/* a page's, airprint.c's letters */

/* print.c's */
extern volatile sig_atomic_t stop;	/* Cancel, or Control-C */
extern const char *nag;			/* said if nothing moves for a while */
void say(const char *s);
void die(const char *s);
void second(void);
void waited(int t);
void moving(void);

/* airprint.c's */
void air_list(const char *where);	/* the printers there are (or at an address), to stdout */
void air_to(const char *where, const char *name);	/* (either may be 0) */
void air_start(long pages, const char *job);	/* pages: 0, not known */
void air_row(const u8 *r);		/* DOTS of them, the left one the top bit */
void air_text(const char *s, int n);	/* a line of it */
void air_page(void);			/* the page's end */
int air_count(int on);			/* from here nothing's sent, only counted; off: how many pages */
int air_end(void);			/* 0, it's taken; 1, it was busy: again, from air_start */

#endif
