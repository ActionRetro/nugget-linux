/*
 * nugdesk: the Nugget Linux desktop in one program, on the Mac Plus
 * (-DMACPLUS) and on the Lisa. It looks and works as the Plus's Nano-X
 * desktop (NADS: desktop/, nxfiles and nanowm), drawn straight to the
 * screen with no window server:
 *
 *   - the menu bar: the triangle (About, Settings, Restart, Shut Down,
 *     Quit Desktop), Apps, Disk, Edit, and the time
 *   - windows framed as on the Lisa: a white caption, the front window's
 *     title white in a black box between bars, a close box at the left, a
 *     grow strip under the ones that resize; an outline while one's
 *     dragged or sized, through the desktop's gray; double-click a title
 *     bar and the window's a tile at the bottom left (NeXTSTEP's
 *     miniwindows) until the tile's clicked
 *   - the desktop's icons down the right (Nugget, the RAM disk, the
 *     Trash) and folder windows of icons, with a scroll bar
 *   - alerts, and the Lisa's Wait box
 *   - apps: Terminal (the shell on a pty), NugMon, Eyes, About
 *
 * The system font is the Plus ROM's Chicago, read from the ROM (the Lisa
 * has none: the kernel's 6x11 there); the terminal's and NugMon's is
 * X's 6x13 (public domain), as the Plus desktop's. On the Plus the kernel
 * draws the pointer (/dev/kcursor, asm/macplus_cursor.h), as for Nano-X:
 * it moves while we're busy. On the Lisa, we draw it.
 *
 * There's no copy of what's under a window: what's uncovered is drawn
 * again (the desktop, then each window from the back). An open menu keeps
 * what's under it, and puts it back.
 *
 * The mouse is /dev/input/mice, the keys the console's (raw: they go to
 * the window in front; Option-N a new terminal, Option-W closes the front
 * window, Option-Q quits), and the console is in graphics mode while we
 * run.
 *
 * NUGDESK_SCRIPT=file: mouse and keys from a file instead, a line each,
 * for testing in MAME (whose mouse a script can't move):
 *   move X Y      the pointer to X, Y
 *   down / up     the button
 *   dbl           a double click
 *   key TEXT      typed (\n, \r, \t, \e, \\ as in C; \cX Control-X)
 *   wait MS       before the next line
 *   osd LINE      a front button's line, as /proc/macplus_buttons says it (v+5, b-)
 */
#include <errno.h>
/* the disk of files' name, where it has none of its own */
#ifdef AMIGA
#define SYSNM	"Amiget"	/* the system's own disk */
#define DISKNM	"Disk"		/* (a floppy, in either drive: pfs looks) */
#else
#define SYSNM	"Nugget"
#define DISKNM	"ProFile"
#endif
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <poll.h>
#include <sys/time.h>
#include <sys/wait.h>

#if defined(__UCLIBC__) && !defined(SE30) && !defined(NEXT)
/*
 * (uClibc's malloc asks sysconf for the page size, and its sysconf is
 * everything at once: the CPUs counted through /sys, by fopen and fgets --
 * stdio, ~5 KB, in the root, which is RAM for good on the Plus and the
 * Lisa. Ours: the page size; the rest not known.)
 */
long sysconf(int name)
{
	return name == _SC_PAGESIZE ? 4096 : -1;
}
long __GI_sysconf(int name) __attribute__((alias("sysconf")));
#endif
static int atoi_(const char *s);		/* (atol's, without the C library's strtol) */
#ifdef __UCLIBC__
/* (ASCII's, as the names here are: the C library's brought a 768-byte table) */
static int nd_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int nd_strncasecmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++) {
		int d = nd_lower((unsigned char)*a) - nd_lower((unsigned char)*b);

		if (d || !*a)
			return d;
	}
	return 0;
}
static int nd_strcasecmp(const char *a, const char *b) { return nd_strncasecmp(a, b, (size_t)-1); }
#define strcasecmp	nd_strcasecmp
#define strncasecmp	nd_strncasecmp
#endif

/* every program the desktop starts gives up its asking to stay in RAM
 * (keep_in, at main), which a child would have from the fork */
static void keep_in(int on);
#define execl(...)	(keep_in(0), execl(__VA_ARGS__))
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <dirent.h>
#if defined(NEXT) || defined(SE30)	/* (MMUMAC's: set_local) */
#include <sys/time.h>
#include <linux/rtc.h>
#endif
#include <stdarg.h>
#include <stdio.h>		/* (rename only) */
#include <linux/fd.h>
#if defined(MACPLUS) && !defined(SINGLE)	/* (the set's: networking) */
#include <sys/socket.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/route.h>
#endif

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned short GR_BITMAP;

#include "font6x11.h"		/* (the build makes these: the kernel's 6x11, */
#include "font6x13.h"		/*  X's 6x13 from Microwindows) */
#include "aboutlogo.h"		/* (desktop/: the About box's logo, 64x64) */
#include "microwindows/src/nanox/wmicons.h"	/* the apps' icons */
#include "nugapp/nugproto.h"	/* apps of their own (the SDK's) */

/*
 * MMUMAC: the MMU Macs' and the NeXT's system (mainline Linux, glibc): the
 * apps in /apps, the games among them, no Plus installer. SE30: the 68030
 * Macs (mac030/: the SE/30 first) -- the Plus's 512 x 342 1-bit screen,
 * drawn on as it is, the pointer ours (no /dev/kcursor), the ROM through
 * /dev/mem (nugget.rom= on the kernel's command line: stage 2's).
 */
#if defined(NEXT) || defined(SE30)
#define MMUMAC	1
#endif
#ifdef SE30
/* (the SE/30's disk Nugget HD, as the Plus's hard disk: /hd on its ext2
 * root, its Applications and Games -- the desktop's first disk, changed as
 * the RAM disk is, its files deleted for good) */
#define UNIXHD	1
#define HD0(v)	((v) == 0)
#else
#define HD0(v)	0
#endif
#ifdef MACPLUS
#ifndef SINGLE
#define MACDISK	1		/* Mac floppies (hfsd: the set's, not the single disk's) */
#define EDITOR	1		/* NugEdit (the set's) */
#endif
#include "asm/macplus_cursor.h"	/* (the kernel's: the pointer it draws) */
#ifdef NEXT
/*
 * The NeXTstation (-DMACPLUS -DSINGLE -DNEXT: the Plus's single disk's
 * desktop, as yet): the screen 1120 x 832, drawn as everywhere else, 1
 * bit a pixel -- into a picture of it here (fb), each change put on the
 * real screen (nx_present, before each wait) in its colors or grays.
 * No /dev/kcursor: we draw the pointer (as the Lisa's desktop does).
 */
#define SW	1120
#define SH	832
#define STRIDE	140
#define MACHINE	"NeXT"
static int nx_color;		/* (the Color's screen: else 4 grays) */
#elif defined(SE30)
/*
 * The 68030 and 68040 Macs: the screen's size as it is (the SE/30's 512 x
 * 342, the LC 575's 640 x 480 -- its rows 1,024 bytes apart, DAFB's), from
 * the framebuffer at the start (screen_size); 1 bit a pixel, as everywhere.
 */
static int scr_sw = 512, scr_sh = 342, scr_stride = 64;
#define SW	scr_sw
#define SH	scr_sh
#define STRIDE	scr_stride
#define SW_MAX	1024		/* (what it's ready for, at most) */
#define SH_MAX	768
#define MACHINE	"Macintosh"
#else
#define SW	512
#define SH	342
#define STRIDE	64
#define MACHINE	"Macintosh"
#endif
#else
#ifdef AMIGA
/*
 * The Amiga 500 (-DAMIGA, amiga/): the Lisa's desktop on a screen of 640 x
 * 512 (interlaced; NTSC's 400 rows, with a500.lace; else half as many), its
 * height read from the framebuffer at the start; Kickstart's Topaz.
 */
static int scr_sh = 512;
#define SW	640
#define SH	scr_sh
#define STRIDE	80
#define MACHINE	"Amiga"
#else
#define SW	720
#define SH	364
#define STRIDE	90
#define MACHINE	"Lisa"
#endif
#define MACDISK	1		/* the ProFile's files: pfs (lisa/pfs.c), as hfsd, */
#define PROFILE	1		/*  its disk drive 0 */
#define FINDER	1		/* the Finder's ways: names on two lines, a View menu,
				 * renaming, a Trash that keeps, icons moved and
				 * shortcuts on the desktop (the Plus's disk is full) */
#define APPMENUS 1		/* the menu bar the front app's (its File, Edit, ...),
				 * the Application menu at the right: System 7's */
#endif
#if defined(MACDISK) && !defined(PROFILE)
#define FLOPPIES 1		/* (Floppy Saver: the Plus set's) */
#endif
#if defined(NEXT) && !defined(APPMENUS)
#define APPMENUS 1		/* (the NeXT: room for the apps' menu bars too) */
#endif
#if defined(MACPLUS) && !defined(SINGLE)
/* the Plus set as the Lisa: the Finder's ways and the apps' menu bars */
#define FINDER	1
#define APPMENUS 1
#define SND_PANEL	1	/* (sound: the networking kernels' /dev/sound) */
#endif
#ifdef AMIGA
#define SND_PANEL	1	/* (Paula's /dev/sound) */
#endif
#if defined(SE30) && defined(SND_PANEL)
#define CPU_MENU	1	/* the Color Classic's PowerPC card: the bar's 68K or
				 * PPC, a menu to switch, and Settings' (cpu_*) */
#endif
#if defined(CPU_MENU) && defined(COLOR8)
#define SETWIN	1		/* Settings as System Settings': its pages listed at the
				 * left, the one chosen at the right (sw_*) */
enum { PG_GEN, PG_APP, PG_DOCK, PG_DISP, PG_NET, PG_N };
static int sw_route(int page, int tab);
#endif
#if defined(PROFILE) || (defined(MACPLUS) && !defined(SINGLE))
#define APPDISK	1		/* apps on a disk, in its Applications and Games
				 * folders (the Lisa's ProFile, a Plus floppy):
				 * the Apps menu's, each run from a copy on the
				 * RAM disk (pf_vol: that disk's icon) */
#endif
#if defined(MACPLUS) && defined(APPDISK) && !defined(MMUMAC)	/* (the MMU Macs: no
				 * piece in one needed -- after a few games, the
				 * largest free piece small however much is free) */
#define ROOMCHECK 1		/* an app's room looked for before it starts;
				 * short, Free Memory: the desktop started again */
#endif

/*
 * What's drawn on is in "bytes" of 8 pixels across (pixb): on the Mac and
 * the Lisa a byte, a bit a pixel; on the NeXT 8 of its own pixels (NATIVE:
 * the Color's 16 bits each -- red, green, blue, alpha -- drawn as they're
 * shown, real grays and colors, not a 1-bit picture's dots made gray). The
 * drawing's the same either way: a byte's pixels put under a mask
 * (b_put), set black (b_or), cleared white (b_clr), inverted (b_xor), all
 * eight put (b_set).
 */
#if defined(NEXT) || defined(COLOR8)
#define NATIVE	1
#endif
#ifdef NEXT			/* (the screen a picture in RAM, its changes
				 * put on the real one: nx_present) */
#define SHADOW	1
#endif
#ifdef COLOR8
/*
 * The LC 575's color desktop (COLOR8): its screen drawn on as it is, a
 * byte a pixel, the palette's index (pal8: 0 black, 255 white, each
 * color's inverse at 255 less its index -- XOR 0xFF inverts) -- the
 * pointer the kernel's, as the SE/30's.
 */
typedef u8 pix;
#define C_WHITE	255
#define C_BLACK	0
#define C_GRAY	236		/* (0x88: the Mac's 50% gray) */
#define C_DIM	7		/* (0xAA: dimmed) */
#define C_PURPLE 102		/* (0x66, 0x33, 0xCC) */
#define C_ACCENT 200		/* (the menu's triangle: red, 0xFF, 0, 0 -- the cube's) */
#define C_XOR	0xFF
/* the beveled grays (the frames, the bar, the menus, the buttons: raised
 * faces lit from the top left) and the highlight's blue */
#define C_FACE	238		/* (0xDD) */
#define C_LITE	239		/* (0xEE: a face not in front) */
#define C_MID	237		/* (0xBB: a face pressed in) */
#define C_SHAD	236		/* (0x88: the shadow side; grayed text) */
#define C_DARK	8		/* (0x55: the lines between) */
#define C_HILITE 72		/* (0x33, 0x66, 0xCC: a menu's chosen item) */
#elif defined(NATIVE)
typedef u16 pix;
#define C_WHITE	0xFFFF
#define C_BLACK	0x000F
#define C_GRAY	0x889F		/* (the Mac's 50% gray: a little blue) */
#define C_DIM	0xAAAF		/* (dimmed: black made this) */
#define C_PURPLE 0x72DF
#define C_ACCENT C_PURPLE	/* (the NeXT's triangle) */
#define C_XOR	0xFFF0		/* (inverting: the alpha kept) */
#endif
#ifdef NATIVE
typedef struct { pix p[8]; } pixb;
#if defined(__powerpc__) && defined(COLOR8)
/*
 * To and from the screen on the PowerPC card: 8 bytes a load and store
 * (lfd, stfd), as the Mac OS's BlockMove -- the screen's on the 68040's
 * bus, past the card, each access its own (uncached), so the fewer the
 * better; glibc's memcpy goes a word at a time (fbbench measures them).
 * d and s alike mod 8, else memcpy.
 */
static void scr_cpy(void *dv, const void *sv, unsigned long n)
{
	unsigned char *d = dv;
	const unsigned char *s = sv;

	if (n < 16 || (((unsigned long)d ^ (unsigned long)s) & 7)) {
		memcpy(d, s, n);
		return;
	}
	while ((unsigned long)d & 7)
		*d++ = *s++, n--;
	while (n >= 32) {
		__asm__ volatile ("lfd 0,0(%1)\n\tlfd 1,8(%1)\n\tlfd 2,16(%1)\n\tlfd 3,24(%1)\n\t"
				  "stfd 0,0(%0)\n\tstfd 1,8(%0)\n\tstfd 2,16(%0)\n\tstfd 3,24(%0)"
				  : : "b" (d), "b" (s) : "fr0", "fr1", "fr2", "fr3", "memory");
		d += 32, s += 32, n -= 32;
	}
	while (n >= 8) {
		__asm__ volatile ("lfd 0,0(%1)\n\tstfd 0,0(%0)" : : "b" (d), "b" (s) : "fr0", "memory");
		d += 8, s += 8, n -= 8;
	}
	while (n--)
		*d++ = *s++;
}
#else
#define scr_cpy	memcpy
#endif
#define B_LONGS	(sizeof(pixb) / 4)
static u32 b_tab[256][B_LONGS];	/* (a byte's 8 pixels, black and white, as longs) */

static void b_tables(void)
{
	int k, i, j;

	for (k = 0; k < 256; k++) {
		pixb e;

		for (i = 0, j = 0x80; i < 8; i++, j >>= 1)
			e.p[i] = k & j ? C_BLACK : C_WHITE;
		memcpy(b_tab[k], &e, sizeof(e));
	}
}

static inline void b_set(pixb *p, u8 v)
{
	const u32 *t = b_tab[v];
	u32 *d = (u32 *)p;

	d[0] = t[0], d[1] = t[1];
	if (B_LONGS == 4)
		d[2] = t[2], d[3] = t[3];
}

static inline void b_put(pixb *p, u8 m, u8 v)
{
	int i;

	if (m == 0xff) {
		b_set(p, v);
		return;
	}
	for (i = 0; m; i++, m <<= 1, v <<= 1)
		if (m & 0x80)
			p->p[i] = v & 0x80 ? C_BLACK : C_WHITE;
}

static inline void b_fill(pixb *p, u8 m, pix c)	/* (a color, under m) */
{
	int i;

	for (i = 0; m; i++, m <<= 1)
		if (m & 0x80)
			p->p[i] = c;
}

#ifdef COLOR8
static pix ink = C_BLACK;		/* (what "black" text and bits are drawn in) */
static inline void b_or(pixb *p, u8 v) { b_fill(p, v, ink); }
#else
static inline void b_or(pixb *p, u8 v) { b_fill(p, v, C_BLACK); }
#endif
static inline void b_clr(pixb *p, u8 v) { b_fill(p, v, C_WHITE); }

static inline void b_xor(pixb *p, u8 m)
{
	int i;

	for (i = 0; m; i++, m <<= 1)
		if (m & 0x80)
			p->p[i] ^= C_XOR;
}

static inline void b_cpy(pixb *d, const pixb *s, u8 m)	/* (s's pixels under m) */
{
	int i;

	if (m == 0xff) {
		*d = *s;
		return;
	}
	for (i = 0; m; i++, m <<= 1)
		if (m & 0x80)
			d->p[i] = s->p[i];
}

/* n bytes' pixels white (a new picture's) */
static void b_white(pixb *p, long n)
{
	u32 *d = (u32 *)p;
	long i;

	for (i = 0; i < n * (long)B_LONGS; i++)
		d[i] = 0xFFFFFFFFu;
}
#else
#define b_cpy(d, s, m)	(*(d) = (*(d) & ~(m)) | (*(s) & (m)))
typedef u8 pixb;
#define scr_cpy	memcpy
#define b_set(p, v)	(*(p) = (v))
#define b_put(p, m, v)	(*(p) = (*(p) & ~(m)) | ((v) & (m)))
#define b_or(p, v)	(*(p) |= (v))
#define b_clr(p, v)	(*(p) &= ~(v))
#define b_xor(p, m)	(*(p) ^= (m))
#endif

static pixb *fb;
static pixb *scr_fb;			/* (the screen's: fb may be a window's picture) */
/* what's drawn on: the screen, or an app's window's picture (fb pointed
 * at it; apps of their own) */
static int stride, surf_w;		/* (STRIDE, SW at the start: main) */

/* (no stdio: uClibc's printf and time zones are a good part of a program
 * here, and every KB of the root is RAM) */
static char *put_num(char *p, unsigned long n, int width)
{
	char t[12];
	int k = 0;

	do
		t[k++] = '0' + n % 10;
	while (n /= 10);
	while (width-- > k)
		*p++ = ' ';
	while (k)
		*p++ = t[--k];
	*p = 0;
	return p;
}

static int hexnum_c(int c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 :
	       c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* a hex number from *p on (spaces first), *p left after it */
static unsigned long hexnum_s(char **p)
{
	unsigned long n = 0;
	int d;

	while (**p == ' ' || **p == '\t')
		(*p)++;
	while ((d = hexnum_c(**p)) >= 0) {
		n = n * 16 + d;
		(*p)++;
	}
	return n;
}

static char *put_str(char *p, const char *s)
{
	while (*s)
		*p++ = *s++;
	*p = 0;
	return p;
}

/* strings, one after another, into d (n long): the last NULL */
static void cat(char *d, int n, ...)
{
	va_list ap;
	const char *s;
	int k = strlen(d);

	va_start(ap, n);
	while ((s = va_arg(ap, const char *)))
		while (*s && k < n - 1)
			d[k++] = *s++;
	d[k] = 0;
	va_end(ap);
}

#define SET(buf, ...)	((buf)[0] = 0, cat(buf, sizeof(buf), __VA_ARGS__, (char *)0))
#define ADD(buf, ...)	cat(buf, sizeof(buf), __VA_ARGS__, (char *)0)

static void say(const char *s)
{
	write(2, s, strlen(s));
}

/* ms from the desktop's start (32-bit sums: a 64-bit multiply and divide
 * are library calls on the 68000, and this is asked several times a loop;
 * good for 24 days) */
/*
 * select(), done with poll(): the same set in and out, but the kernel's
 * work is less -- select zeroes and copies three sets each way, and on the
 * Lisa a round trip between two processes was 42 ms through select, 37
 * through poll (lisa/test/rtt.sh).
 */
#ifdef SHADOW
static void nx_present(void);
static long long now_ms(void);
#endif

static int poll_set(int maxfd, fd_set *rd, struct timeval *tv)
{
	struct pollfd pf[32];
	int np = 0, fd, n, i;

	for (fd = 0; fd <= maxfd && np < 32; fd++)
		if (FD_ISSET(fd, rd)) {
			pf[np].fd = fd;
			pf[np].events = POLLIN;
			pf[np++].revents = 0;
		}
#ifdef SHADOW
	/*
	 * What's been drawn, on the screen -- but more come already (an app
	 * drawing its window, a batch at a time) and the screen shown less
	 * than a 30th of a second ago: those first. A window drawn in that
	 * time shows whole, not row by row; a game's frames still 30 a second.
	 */
	{
		static long long shown_at;
		long long t = now_ms();

		if (t - shown_at < 33 && poll(pf, np, 0) > 0)
			n = -2;
		else {
			nx_present();
			shown_at = now_ms();
			n = -1;
		}
	}
	if (n == -2) {
		for (i = 0; i < np; i++)
			pf[i].revents = 0;
		n = poll(pf, np, 0);
	} else
#endif
	n = poll(pf, np, tv ? (int)tv->tv_sec * 1000 + (int)tv->tv_usec / 1000 : -1);	/* (32-bit: no __divdi3) */
	FD_ZERO(rd);
	if (n > 0)
		for (i = 0; i < np; i++)
			if (pf[i].revents & (POLLIN | POLLHUP | POLLERR))
				FD_SET(pf[i].fd, rd);
	return n;
}

/* the main loop's clock, read once a turn (after its wait): for what runs
 * each turn and only wants roughly when -- the ticks, the clock, the
 * drives, the tray. Each read is a system call, 1-2 ms on the Lisa, and a
 * turn took five or six of them: a mouse moved by hand is ~60 turns a
 * second, and that was most of the machine */
static long long loop_ms;

#ifdef KEYLOG
/*
 * (A test build, NUGDESK_CFLAGS=-DKEYLOG: each key's time from read to
 * drawn, to /tmp/keylog -- in the desktop's own window, at once; an app's,
 * when its next drawing is on the screen.)
 */
static long long kl_t0;
static int kl_app;
int kl_frows;

static long long kl_now(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (long long)tv.tv_sec * 1000000 + tv.tv_usec;
}

static void kl_done(const char *where)
{
	FILE *f;

	if (!kl_t0 || !(f = fopen("/tmp/keylog", "a")))
		return;
	fprintf(f, "%s %lld frows %d\n", where, (kl_now() - kl_t0) / 1000, kl_frows);
	kl_frows = 0;
	fclose(f);
	kl_t0 = 0;
}
#endif

/* (the screen's blanks counted, by the kernel, read where it keeps them
 * -- MACPLUSFB_VBLADDR: no MMU; 16.6 ms each. The clock's 40 ms steps
 * were too coarse to pace an app's drags by: see blank_ms) */
#define MACPLUSFB_VBLADDR _IOR('F', 0x95, unsigned long)
static volatile unsigned long *vbl_cnt;

static long long now_ms(void);

/* ms, by the blanks (16.6 ms apart), where the clock (now_ms) moves by 40 */
static long long blank_ms(void)
{
	unsigned long n;

	if (!vbl_cnt)
		return now_ms();
	n = *vbl_cnt;
	return (long long)n * 16 + (n * 5 >> 3);
}

static long long now_ms(void)
{
	static long base = -1;
	struct timeval tv;

	gettimeofday(&tv, NULL);
	if (base < 0)
		base = tv.tv_sec;
	return (long)(tv.tv_sec - base) * 1000 + (long)tv.tv_usec / 1000;
}

#ifdef TLOG	/* (a test's, NUGDESK_CFLAGS=-DTLOG: when each thing happened,
		 * in /tmp/tl -- the clock's ms, the CPU's, what) */
#include <sys/times.h>
static void tl(const char *a, const char *b)
{
	char t[200], *p = put_num(t, (unsigned long)blank_ms(), 0);
	int fd = open("/tmp/tl", O_WRONLY | O_CREAT | O_APPEND, 0644);
	struct tms tt;

	times(&tt);	/* (its time on the CPU too, in 100ths: against the clock's) */
	*p++ = ' ';
	p = put_num(p, (unsigned long)(tt.tms_utime + tt.tms_stime), 0);
	*p++ = ' ';
	p = put_str(p, a);
	*p++ = ' ';
	strncpy(p, b ? b : "", 60);
	p[60] = 0;
	p += strlen(p);
	*p++ = '\n';
	write(fd, t, p - t);
	close(fd);
}
#else
#define tl(a, b)
#endif

#ifdef BOOTTRACE	/* (VERBOSE builds: the start's steps on the console, before
			 * the desktop has the screen, and in /root/nugdesk.trace,
			 * on the disk at once -- a start that stops, seen where) */
static char *put_num(char *p, unsigned long v, int w);
static void bt(const char *s)
{
	int fd = open("/root/nugdesk.trace", O_WRONLY | O_CREAT | O_APPEND, 0644);
	char t[160], *p = t;

	p = put_num(p, (unsigned long)now_ms(), 0);
	*p++ = ' ';
	*p++ = 'm';
	*p++ = 's';
	*p++ = ' ';
	strncpy(p, s, 120);
	p[120] = 0;
	p += strlen(p);
	*p++ = '\n';
	write(2, "nugdesk: ", 9);
	write(2, t, p - t);
	if (fd >= 0) {
		write(fd, t, p - t);
		fsync(fd);
		close(fd);
	}
}
#else
/* (every build: the start's steps kept in memory, each at the system's
 * uptime, and added to /root/boot-times once the desktop's up -- rcS's
 * and /etc/profile's lines before them; one write, no fsync each step) */
static char bt_buf[1024];
static int bt_n;
static char *put_num(char *p, unsigned long v, int w);
static void bt(const char *s)
{
	char u[32];
	int fd, k, i;

	if (bt_n > (int)sizeof(bt_buf) - 64)
		return;
	fd = open("/proc/uptime", O_RDONLY);
	k = fd >= 0 ? read(fd, u, sizeof(u) - 1) : 0;

	if (fd >= 0)
		close(fd);
	if (k < 0)
		k = 0;
	for (i = 0; i < k && u[i] != ' ' && bt_n < (int)sizeof(bt_buf) - 2; i++)
		bt_buf[bt_n++] = u[i];
	bt_buf[bt_n++] = ' ';
	for (i = 0; s[i] && bt_n < (int)sizeof(bt_buf) - 2; i++)
		bt_buf[bt_n++] = s[i];
	bt_buf[bt_n++] = '\n';
}

static void bt_save(void)
{
	int fd = open("/root/boot-times", O_WRONLY | O_CREAT | O_APPEND, 0644);

	if (fd >= 0) {
		write(fd, bt_buf, bt_n);
		close(fd);
	}
	bt_n = 0;
}
#endif

static int quit;
static int button;			/* the mouse's, as last seen */
struct win;
static void open_menu_at(struct win *owner, int which);

/* pipes from helpers, watched in the main loop: fd and what reads it */
#define NWATCH	8
static struct { int fd; void (*read)(void); } watch[NWATCH];

static void fd_watch(int fd, void (*rd)(void))
{
	int i;

	for (i = 0; i < NWATCH; i++)
		if (!watch[i].read) {
			watch[i].fd = fd;
			watch[i].read = rd;
			return;
		}
}

static void fd_unwatch(int fd)
{
	int i;

	for (i = 0; i < NWATCH; i++)
		if (watch[i].read && watch[i].fd == fd)
			watch[i].read = NULL;
}

/* ---- drawing, within clip ---- */

struct rect {
	int x0, y0, x1, y1;		/* x1, y1 past the edge */
};

static struct rect clip;		/* (the screen's at the start: main) */

enum { WHITE, BLACK, GRAY, INVERT, DIM, DESK, PAT, FACE, HILITE };	/* DIM: half the pixels white;
						 * DESK the desktop's pattern; PAT fill_pat's;
						 * FACE a raised gray (white but in color),
						 * HILITE the chosen's (black but in color) */

static int max(int a, int b) { return a > b ? a : b; }
static int min(int a, int b) { return a < b ? a : b; }

static struct rect r_and(struct rect a, struct rect b)
{
	struct rect r = { max(a.x0, b.x0), max(a.y0, b.y0), min(a.x1, b.x1), min(a.y1, b.y1) };

	return r;
}

static int r_empty(struct rect r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }
static int r_eq(struct rect a, struct rect b)
{
	return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}

static struct rect R(int x0, int y0, int x1, int y1)
{
	struct rect r = { x0, y0, x1, y1 };

	return r;
}

static int r_in(struct rect r, int x, int y)
{
	return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1;
}

/* the desktop's pattern, lined up with the screen: the Mac's 50% gray,
 * unless Wallpaper's changed it */
static u8 desk_pat[8] = { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 };
#ifdef COLOR8
/* (the color Macs': a pattern in color -- 8 x 8 of the palette's colors,
 * shown in desk_pat's place while desk_c8; desk_pat then its 1-bit
 * likeness, the apps' and the glass windows') */
static u8 desk_pat8[64];
static int desk_c8;
#endif
#if defined(MACPLUS) && defined(FINDER)
/*
 * Or a picture (Wallpaper's): a MacPaint document from the disk's Wallpapers
 * folder, the screen's size -- its top left on the screen's, under the
 * menu bar its top rows. NULL: the pattern.
 */
#define WALLPICS 1
/* (a picture as kept, read and made by mkwallpapers.py: the Plus's screen,
 * 512 x 342 -- on a bigger one, the desktop's a copy of it the screen's
 * size, the picture in the middle, the pattern around it: DESK_*) */
#ifdef SE30
#define PIC_STRIDE	64
#define PIC_H		342
#else
#define PIC_STRIDE	STRIDE
#define PIC_H		SH
#endif
#define PIC_BYTES	(PIC_STRIDE * PIC_H)
#define PIC_NAME(p)	((char *)(p) + PIC_BYTES)	/* (its name after it: 32 bytes) */
#define DESK_BYTES	((long)STRIDE * SH)
#define DESK_NAME(p)	((char *)(p) + DESK_BYTES)
#define TH_W	170		/* the Wallpaper window's preview: a third its size */
#define TH_H	114
#define TH_WW	11		/* (its rows' words) */
/*
 * mkwallpapers.py's pictures, after the MacPaint document: the picture's
 * bits as they are (PIC_BYTES), "NUGR", then the preview ("NUGT", its rows:
 * TH_BYTES) -- at the start, the bits read straight into the desktop's,
 * nothing to unpack (a dithered photo's PackBits is all but as big, and
 * unpacking it took 0.22 s in MAME).
 */
#define TH_BYTES	(4 + TH_H * TH_WW * 2)
#define RAW_AT(size)	((size) - TH_BYTES - 4 - PIC_BYTES)
static u8 *desk_pic;
#define desk_pic_name	(desk_pic ? DESK_NAME(desk_pic) : "")
#ifdef COLOR8
/* (the color Macs': the picture in color, a byte a pixel, the screen's
 * size -- with desk_pic, which it's the same picture as (desk_pic8_of):
 * another picture or a pattern, and it's not shown. The 1-bit one still
 * the glass windows' and the Plus's) */
static u8 *desk_pic8;
static const u8 *desk_pic8_of;
#define DESK8	(desk_pic8 && desk_pic8_of == desk_pic && desk_pic)
#endif

/*
 * The pictures' words, in one string, each after the last's NUL: a string's
 * address costs a slot in the data (-msep-data's table), and the desktop's
 * data is at its 32 KB block's limit -- one slot, not twenty.
 */
enum { T_WPDESK, T_WALLS, T_WPSEL, T_CANT, T_CHOOSE, T_SET, T_LOOK, T_NOFOLD, T_NOPICS,
       T_NOMEM, T_OPEN, T_PNTG, T_USEIT, T_NOW, T_PICEQ, T_PATTERN, T_PICTURE, T_DEFAULT, T_MAGIC, T_RAW, T_BAYER,
       T_PC3 };

static const char *wpt(int i)
{
	const char *t = "/tmp/.wpdesk\0:Wallpapers:\0/tmp/.wpsel\0Can't read it.\0"
		"Choose a picture first.\0Desktop picture set.\0Looking...\0No Wallpapers folder.\0"
		"No pictures in Wallpapers.\0Not enough memory.\0Opening it...\0PNTG\0"
		"Set Desktop to use it.\0This is the desktop's now.\0picture=\0Pattern\0Picture\0"
		"Ladybug\0"		/* (the desktop's picture till another's chosen) */
		"NUGT\0"		/* (a picture's preview, after it) */
		"NUGR\0"		/* (its bits as they are, before that) */
		/* (a 4 by 4 ordered dither's thresholds, the bits in 3: each + 1) */
		"\1\11\3\13\15\5\17\7\4\14\2\12\20\10\16\6\0\1\2\2\3\2\3\3\4";

	while (i--)
		t += strlen(t) + 1;
	return t;
}

/* the picture's part in r (and the clip): its bytes straight in, the edge
 * bytes' pixels in r only */
static void pic_fill(struct rect r)
{
	int y, bx0, bx1;
	u8 m0, m1;

	r = r_and(r, clip);
	if (r_empty(r))
		return;
#ifdef COLOR8
	if (DESK8) {			/* (in color: its rows' bytes straight in) */
		for (y = r.y0; y < r.y1; y++)
			scr_cpy(fb[y * stride].p + r.x0, desk_pic8 + (long)y * SW + r.x0, r.x1 - r.x0);
		return;
	}
#endif
	bx0 = r.x0 >> 3, bx1 = (r.x1 - 1) >> 3;
	m0 = 0xff >> (r.x0 & 7), m1 = 0xff << (7 - ((r.x1 - 1) & 7));
	if (bx0 == bx1)
		m0 &= m1;
	for (y = r.y0; y < r.y1; y++) {
		pixb *d = fb + y * stride;
		const u8 *b = desk_pic + y * STRIDE;

		b_put(&d[bx0], m0, b[bx0]);
		if (bx1 > bx0) {
#ifdef NATIVE
			int k;

			for (k = bx0 + 1; k < bx1; k++)
				b_set(&d[k], b[k]);
#else
			if (bx1 - bx0 > 1)
				memcpy(d + bx0 + 1, b + bx0 + 1, bx1 - bx0 - 1);
#endif
			b_put(&d[bx1], m1, b[bx1]);
		}
	}
}
#endif
static const u8 *fill_pat;		/* PAT's, its top left at fill_ox, fill_oy */
static int fill_ox, fill_oy;

/* draw68000.S: a fill's rows, a line of text's scanline, by hand */
void fill_rows(u8 *p, long stride, long h, long longs, long m0, long m1,
	       const u32 *tab, long how);
void text_row(u8 *row, const u16 *const *gp, const u8 *wid, long n, long nb,
	      long r2, long white);

/* the byte of pattern pat on row y */
static u8 pat_byte(int pat, int y)
{
	return pat == BLACK ? 0xff : pat == GRAY ? ((y & 1) ? 0x55 : 0xAA) :
	       pat == DIM ? ((y & 1) ? 0xAA : 0x55) : pat == DESK ? desk_pat[y & 7] :
	       pat == PAT ? (u8)(fill_pat[(y - fill_oy) & 7] >> (fill_ox & 7) |
				 fill_pat[(y - fill_oy) & 7] << (8 - (fill_ox & 7))) : 0;
}

#ifdef NATIVE
/* is the desktop's pattern the 50% gray (either way round)? then it's
 * shown as a gray, not dots */
static int desk_is_gray(void)
{
	int i;

#ifdef COLOR8
	if (desk_c8)
		return 0;
#endif
	for (i = 0; i < 8; i++)
		if ((desk_pat[i] != 0xAA && desk_pat[i] != 0x55) || desk_pat[i] == desk_pat[i ^ 1])
			return 0;
	return 1;
}

static pix nx_xor = C_XOR;	/* (INVERT's: the outline's, its own) */
#ifdef COLOR8
static u8 dim8[256];		/* (DIM's: each color halfway to white -- pal_init) */
static void pal_put(int all);
#endif

/* r (clipped already) in color c, or (c 0) as pat says: the NeXT's way */
static void nfill(struct rect r, int pat, pix c)
{
	int y, x, w = r.x1 - r.x0;

	if (!c)
		c = pat == WHITE ? C_WHITE : pat == BLACK ? C_BLACK : pat == GRAY ? C_GRAY :
		    pat == DESK && desk_is_gray() ? C_GRAY : 0;
#ifdef COLOR8
	for (y = r.y0; y < r.y1; y++) {
		u8 *d = fb[y * stride].p + r.x0;

		if (c || pat == BLACK)
			memset(d, c, w);
		else if (pat == INVERT)
			for (x = 0; x < w; x++)
				d[x] ^= nx_xor;
		else if (pat == DIM)
			for (x = 0; x < w; x++)
				d[x] = dim8[d[x]];
		else if (pat == DESK && desk_c8) {	/* (a pattern in color) */
			const u8 *pr = desk_pat8 + (y & 7) * 8;

			for (x = 0; x < w; x++)
				d[x] = pr[(r.x0 + x) & 7];
		} else {
			u8 v = pat_byte(pat, y);

			for (x = 0; x < w; x++)
				d[x] = v & (0x80 >> ((r.x0 + x) & 7)) ? C_BLACK : C_WHITE;
		}
	}
	return;
#endif
	for (y = r.y0; y < r.y1; y++) {
		pix *d = fb[y * stride].p + r.x0;

		if (c) {
			u32 cc = (u32)c << 16 | c;

			x = 0;
			if ((long)d & 2)
				d[x++] = c;
			for (; x + 2 <= w; x += 2)
				*(u32 *)(d + x) = cc;
			if (x < w)
				d[x] = c;
		} else if (pat == INVERT) {
			for (x = 0; x < w; x++)
				d[x] ^= nx_xor;
		} else if (pat == DIM) {	/* (halfway to white) */
			for (x = 0; x < w; x++)
				if (d[x] != C_WHITE)
					d[x] = (((d[x] >> 1) & 0x7770) + 0x8880) | 0xF;
		} else {			/* (a pattern's dots: black and white) */
			u8 v = pat_byte(pat, y);

			for (x = 0; x < w; x++)
				d[x] = v & (0x80 >> ((r.x0 + x) & 7)) ? C_BLACK : C_WHITE;
		}
	}
}

/* x0, y0 to x1, y1 in a color of the NeXT's own */
static void fill_c(int x0, int y0, int x1, int y1, pix c)
{
	struct rect r = r_and(R(x0, y0, x1, y1), clip);

	if (!r_empty(r))
		nfill(r, BLACK, c);
}
#endif

#ifdef AMIGA
#include "amiga-rom.h"

static int banding;		/* (below: drawing in a band) */

/*
 * r filled by the blitter, if it's big enough to be worth the call (small
 * ones the 68000 does as soon) and on the screen or in the band, both in
 * chip RAM: 1, else 0.
 */
static int fill_rom(struct rect r, int pat)
{
	static u16 tab[8];
	struct rom_bitmap *b = &rom_scr;
	int w = r.x1 - r.x0, h = r.y1 - r.y0, i;

	if (!rom_gfx || h < 6 || w < 24 || (long)w * h < 800 || stride != STRIDE)
		return 0;
	if (fb != scr_fb) {
		if (!banding)
			return 0;
		b = &rom_band;
		r.y0 -= rom_band_y, r.y1 -= rom_band_y;
	}
	if (!rom_in(b, r.x0, r.y0, r.x1, r.y1))
		return 0;
	if (pat == WHITE || pat == BLACK)
		rom_fill(b, r.x0, r.y0, r.x1, r.y1, pat == BLACK, ROM_JAM1, NULL);
	else if (pat == INVERT)
		rom_fill(b, r.x0, r.y0, r.x1, r.y1, 1, ROM_COMPLEMENT, NULL);
	else {
		for (i = 0; i < 8; i++)		/* (the pattern's rows: the bitmap's) */
			tab[i] = pat_byte(pat, i + (b == &rom_band ? rom_band_y : 0)) * 0x101;
		if (pat == DIM)
			rom_fill(b, r.x0, r.y0, r.x1, r.y1, 0, ROM_JAM1, tab);
		else
			rom_fill(b, r.x0, r.y0, r.x1, r.y1, 1, ROM_JAM2, tab);
	}
	return 1;
}
#endif

static void fill(int x0, int y0, int x1, int y1, int pat)
{
	struct rect r = r_and(R(x0, y0, x1, y1), clip);
	int y;
	pixb *row;

	if (r_empty(r))
		return;
#ifdef COLOR8
	if (pat == FACE || pat == HILITE) {
		nfill(r, BLACK, pat == FACE ? C_FACE : C_HILITE);
		return;
	}
#else
	if (pat == FACE)
		pat = WHITE;
	else if (pat == HILITE)
		pat = BLACK;
#endif
#ifdef NATIVE
	nfill(r, pat, 0);
	return;
#endif
#ifdef AMIGA
	if (fill_rom(r, pat))
		return;
#endif
	/*
	 * The rows by hand (fill_rows): what's the same on each -- the edges'
	 * masks, the middle's bytes, words and longs, the pattern's eight
	 * rows -- worked out once here, not each row. (The middle lines up the
	 * same on every row only when the stride's even: else, as below.)
	 */
	if (!(stride & 1)) {
		int b0 = r.x0 >> 3, b1 = (r.x1 - 1) >> 3, mid = b1 - b0 - 1, i,
		    n = r.y1 - r.y0 < 8 ? r.y1 - r.y0 : 8;
		long how = pat == INVERT ? 1 : pat == DIM ? 2 : 0, longs = 0;
		u8 m0 = 0xff >> (r.x0 & 7), m1 = 0xff << (7 - ((r.x1 - 1) & 7));
		u32 tab[8];

		/* (the rows' bytes, as the longs the rows use: a solid fill's one
		 * in all eight; else only the rows there are -- most fills are
		 * small, and pat_byte for each of eight cost what the rows did) */
		if (pat == WHITE || pat == BLACK || pat == INVERT) {
			u32 v = pat == WHITE ? 0 : 0xffffffffu;

			for (i = 0; i < 8; i++)
				tab[i] = v;
		} else
			for (i = 0; i < n; i++) {
				u8 v = pat_byte(pat, r.y0 + i);

				tab[i] = (pat == DIM ? (u8)~v : v) * 0x01010101u;
			}
		row = fb + r.y0 * stride + b0;
		if (b0 == b1)
			m0 &= m1;
		else {
			how |= 0x800;			/* (a last byte, under m1) */
			if (mid > 0) {
				if ((long)(row + 1) & 1) {	/* (a byte first: then even) */
					how |= 0x100;
					mid--;
				}
				longs = mid >> 2;
				if (mid & 2)
					how |= 0x200;
				if (mid & 1)
					how |= 0x400;
			}
		}
		fill_rows((u8 *)row, stride, r.y1 - r.y0, longs, m0, m1, tab, how);
		return;
	}
	for (y = r.y0, row = fb + r.y0 * stride; y < r.y1; y++, row += stride) {
		u8 v;
		int b0 = r.x0 >> 3, b1 = (r.x1 - 1) >> 3, b;
		u8 m0 = 0xff >> (r.x0 & 7), m1 = 0xff << (7 - ((r.x1 - 1) & 7));

		v = pat_byte(pat, y);
		if (b0 == b1)
			m0 &= m1;
		if (pat == INVERT || pat == DIM) {
			if (pat == INVERT) {
				b_xor(&row[b0], m0);
				for (b = b0 + 1; b < b1; b++)
					b_xor(&row[b], 0xff);
				if (b0 != b1)
					b_xor(&row[b1], m1);
			} else {
				b_clr(&row[b0], v & m0);
				for (b = b0 + 1; b < b1; b++)
					b_clr(&row[b], v);
				if (b0 != b1)
					b_clr(&row[b1], v & m1);
			}
			continue;
		}
		b_put(&row[b0], m0, v);
		if (b0 != b1) {
			for (b = b0 + 1; b < b1; b++)
				b_set(&row[b], v);
			b_put(&row[b1], m1, v);
		}
	}
}

/* a rectangle's outline, w by h at x, y (as GrRect) */
static void rect(int x, int y, int w, int h, int pat)
{
	fill(x, y, x + w, y + 1, pat);
	fill(x, y + h - 1, x + w, y + h, pat);
	fill(x, y + 1, x + 1, y + h - 1, pat);
	fill(x + w - 1, y + 1, x + w, y + h - 1, pat);
}

#ifdef COLOR8
static void rect_c(int x, int y, int w, int h, pix c)
{
	fill_c(x, y, x + w, y + 1, c);
	fill_c(x, y + h - 1, x + w, y + h, c);
	fill_c(x, y + 1, x + 1, y + h - 1, c);
	fill_c(x + w - 1, y + 1, x + w, y + h - 1, c);
}

/* x0, y0 to x1, y1's edge lit: white at the top and left, the shadow at
 * the bottom and right (in: the other way, pressed) */
static void bevel(int x0, int y0, int x1, int y1, int in)
{
	pix a = in ? C_SHAD : C_WHITE, b = in ? C_WHITE : C_SHAD;

	fill_c(x0, y0, x1 - 1, y0 + 1, a);
	fill_c(x0, y0 + 1, x0 + 1, y1 - 1, a);
	fill_c(x0 + 1, y1 - 1, x1, y1, b);
	fill_c(x1 - 1, y0 + 1, x1, y1 - 1, b);
}

/* text in a color of its own */
static void text(int x, int y, const char *s, int color);
static void text_ink(int x, int y, const char *s, pix c)
{
	ink = c;
	text(x, y, s, BLACK);
	ink = C_BLACK;
}
#endif

#ifdef COLOR8
/*
 * A scroll bar in color, sbw wide and h high at x, y (its line at the
 * left x): raised arrow boxes, the track sunk (pale when there's nothing
 * to scroll), the thumb a raised face with a grip, at ty (-1: none). Each
 * pixel drawn once, as the 1-bit bar's (drawn twice, it flashed).
 */
static void vbar8(int x, int y, int h, int sbw, int ty)
{
	int i, b = y + h - sbw;

	fill_c(x, y, x + 1, y + h, C_DARK);
	fill_c(x + 1, y, x + sbw, y + sbw - 1, C_FACE);
	bevel(x + 1, y, x + sbw, y + sbw - 1, 0);
	fill_c(x + 1, b + 1, x + sbw, y + h, C_FACE);
	bevel(x + 1, b + 1, x + sbw, y + h, 0);
	fill_c(x + 1, y + sbw - 1, x + sbw, y + sbw, C_DARK);
	fill_c(x + 1, b, x + sbw, b + 1, C_DARK);
	for (i = 0; i < 4; i++) {		/* the arrows */
		fill_c(x + 8 - i, y + 5 + i, x + 9 + i, y + 6 + i, C_BLACK);
		fill_c(x + 8 - i, y + h - 6 - i, x + 9 + i, y + h - 5 - i, C_BLACK);
	}
	if (ty < 0) {
		fill_c(x + 1, y + sbw, x + sbw, b, C_LITE);
		return;
	}
	/* the track, its shadow at the top and the left (in), above the thumb, below */
	if (ty > y + sbw) {
		fill_c(x + 1, y + sbw, x + 2, ty, C_SHAD);
		fill_c(x + 2, y + sbw, x + sbw, y + sbw + 1, C_SHAD);
		fill_c(x + 2, y + sbw + 1, x + sbw, ty, C_MID);
	}
	fill_c(x + 1, ty + sbw, x + 2, b, C_SHAD);
	fill_c(x + 2, ty + sbw, x + sbw, b, C_MID);
	/* the thumb */
	fill_c(x + 1, ty, x + sbw, ty + 1, C_DARK);
	fill_c(x + 1, ty + sbw - 1, x + sbw, ty + sbw, C_DARK);
	fill_c(x + 2, ty + 2, x + sbw - 1, ty + sbw - 2, C_FACE);
	bevel(x + 1, ty + 1, x + sbw, ty + sbw - 1, 0);
	for (i = -2; i <= 2; i += 2) {		/* its grip */
		int gy = ty + sbw / 2 + i - 1;

		fill_c(x + 5, gy, x + sbw - 5, gy + 1, C_SHAD);
		fill_c(x + 6, gy + 1, x + sbw - 4, gy + 2, C_WHITE);
	}
}
#endif

/* the n first bits of v at x, y: how they're put */
enum { P_COPY, P_SET, P_CLR, P_XOR };

static void put_bits(int x, int y, u16 v, int n, int how)
{
	unsigned int vv, mm, allow = ~0u;
	int b, i;

	if (n <= 0 || y < clip.y0 || y >= clip.y1 || x >= clip.x1 || x + n <= clip.x0)
		return;
	if (x < clip.x0 || x + n > clip.x1) {
		allow = 0;
		for (i = 0; i < n; i++)
			if (x + i >= clip.x0 && x + i < clip.x1)
				allow |= 0x800000u >> ((x & 7) + i);
	}
	/* 24 bits: the first pixel at bit 23 - (x & 7) */
	vv = ((unsigned int)v << 8) >> (x & 7);
	mm = ((((0xffffu << (16 - n)) & 0xffff) << 8) >> (x & 7)) & allow;
	if (how != P_COPY)
		mm &= vv;
	for (b = 0; b < 3; b++) {
		int bx = (x >> 3) + b;
		u8 bm = mm >> (16 - 8 * b), bv = vv >> (16 - 8 * b);
		pixb *p;

		if (!bm || bx < 0 || bx >= stride)
			continue;
		p = fb + y * stride + bx;
		switch (how) {
		case P_COPY: b_put(p, bm, bv); break;
		case P_SET: b_or(p, bm); break;
		case P_CLR: b_clr(p, bm); break;
		case P_XOR: b_xor(p, bm); break;
		}
	}
}

/* a bitmap of w by h, rows of (w + 15) / 16 words */
static void blit_s(int x, int y, int w, int h, const u16 *bits, int words, int how)
{
	int r, c;

	for (r = 0; r < h; r++)
		for (c = 0; c < (w + 15) / 16; c++)
			put_bits(x + 16 * c, y + r, bits[r * words + c], min(16, w - 16 * c), how);
}

static void blit(int x, int y, int w, int h, const u16 *bits, int how)
{
	int r, c, words = (w + 15) / 16;

	/* (copied on a byte, all of its width inside the clip: its rows' bytes
	 * straight in -- a paint program's picture, sent whole) */
	if (how == P_COPY && !(x & 7) && x >= clip.x0 && x + w <= clip.x1 && x >= 0 &&
	    x + w <= surf_w) {
		int nb = w >> 3, tail = w & 7;
		u8 tm = 0xff << (8 - tail);
		pixb *row = fb + (y > clip.y0 ? y : clip.y0) * stride + (x >> 3);

		for (r = y < clip.y0 ? clip.y0 - y : 0; r < h && y + r < clip.y1; r++, row += stride) {
			const u8 *src = (const u8 *)(bits + r * words);

#ifdef NATIVE
			for (c = 0; c < nb; c++)
				b_set(&row[c], src[c]);
#else
			memcpy(row, src, nb);
#endif
			if (tail)
				b_put(&row[nb], tm, src[nb]);
		}
		return;
	}
	/* (all of it inside the clip: its rows straight, a word shifted once
	 * and put in its three bytes, without put_bits' checks a word -- an
	 * icon's mask and picture, two of these, were each 64 calls) */
	if (x >= clip.x0 && x + w <= clip.x1 && y >= clip.y0 && y + h <= clip.y1 &&
	    x >= 0 && y >= 0 && x + w <= surf_w) {
		int sh = x & 7;
		pixb *row = fb + y * stride + (x >> 3);

		for (r = 0; r < h; r++, row += stride) {
			const u16 *src = bits + r * words;
			pixb *p = row;

			for (c = 0; c < words; c++, p += 2) {
				int n = w - 16 * c;
				unsigned int vv = ((unsigned int)src[c] << 8) >> sh;
				unsigned int mm = (((n >= 16 ? 0xffffu : (0xffffu << (16 - n)) & 0xffff) << 8)) >> sh;
				int b;

				if (how != P_COPY)
					mm &= vv;
				for (b = 0; b < 3; b++) {
					u8 bm = mm >> (16 - 8 * b), bv = vv >> (16 - 8 * b);

					if (!bm)
						continue;
					switch (how) {
					case P_COPY: b_put(&p[b], bm, bv); break;
					case P_SET: b_or(&p[b], bm); break;
					case P_CLR: b_clr(&p[b], bm); break;
					case P_XOR: b_xor(&p[b], bm); break;
					}
				}
			}
		}
		return;
	}
	for (r = 0; r < h; r++)
		for (c = 0; c < words; c++)
			put_bits(x + 16 * c, y + r, bits[r * words + c], min(16, w - 16 * c), how);
}

static unsigned int isqrt(unsigned int v)
{
	unsigned int r = 0, b = 1u << 30;

	while (b > v)
		b >>= 2;
	while (b) {
		if (v >= r + b) {
			v -= r + b;
			r = (r >> 1) + b;
		} else
			r >>= 1;
		b >>= 2;
	}
	return r;
}

/* ---- fonts ---- */

/*
 * The system font (menus, titles, labels, dialogs): Chicago 12, the Plus
 * ROM's own (FONT 12 in its resources), its printable ASCII copied out as
 * the Plus desktop's server does (genfont.c); the kernel's 6x11 where
 * there's no such ROM (the Lisa).
 */
#define CH_FIRST	32
#define CH_COUNT	95
/* (these three: malloc'd, by the desktop only -- FrogSurf and modem are
 * this program too, and every process of it would carry them in bss) */
static u16 *sf_bits;		/* [CH_COUNT * 16] */
static u8 sf_w[CH_COUNT];
static int font_h = 11, font_asc = 9;

static int sf_alloc(void)
{
	if (!sf_bits)
		sf_bits = calloc(CH_COUNT * 16, sizeof(*sf_bits));
	return sf_bits != NULL;
}

static void sysfont_6x11(void)
{
	int c, r;

	if (!sf_alloc())
		return;

	for (c = 0; c < CH_COUNT; c++) {
		sf_w[c] = 6;
		for (r = 0; r < 11; r++)
			sf_bits[c * 16 + r] = font6x11[(CH_FIRST + c) * 11 + r] << 8;
	}
	font_h = 11;
	font_asc = 9;
}

#ifdef AMIGA
/*
 * The system font: Topaz 8 from the Kickstart ROM, wherever in it this
 * version has it (its TextFont: 8 high, 8 wide, characters 0x20 to 0xFF,
 * the name "topaz.font"). Interlaced, each row twice: as Workbench shows
 * it, 16 rows high, and steady -- both fields have the same rows.
 */
static int sysfont_topaz(void)
{
	const u16 *end = (const u16 *)0xFFFFE0, *w;
	unsigned long size = *(const unsigned long *)0xFFFFEC;	/* (the ROM's: its own word) */
	int twice = SH > 300, c, y;

	if (size != 0x40000 && size != 0x80000)
		return 0;
	for (w = (const u16 *)(0x1000000 - size); w < end; w++) {
		unsigned long name, bits, loc;
		int mod;

		if (w[9] != 0x20ff || w[3] != 8 || w[5] != 8 || w[7] != 1)
			continue;
		name = (unsigned long)w[0] << 16 | w[1];
		bits = (unsigned long)w[10] << 16 | w[11];
		mod = w[12];
		loc = (unsigned long)w[13] << 16 | w[14];
		if (name < 0xF80000 || name >= 0xFFFFF0 || memcmp((const char *)name, "topaz", 5) ||
		    bits < 0xF80000 || bits >= 0xFFF000 || loc < 0xF80000 || loc >= 0xFFF000 || (loc & 1))
			continue;
		if (!sf_alloc())
			return 0;
		for (c = 0; c < CH_COUNT; c++) {
			int at = ((const u16 *)loc)[2 * c];	/* (its first bit; then its width) */

			sf_w[c] = 8;
			for (y = 0; y < 8; y++) {
				const u8 *b = (const u8 *)bits + y * mod + (at >> 3);
				u16 v = (u16)((b[0] << 8 | b[1]) << (at & 7)) & 0xff00;

				if (twice)
					sf_bits[c * 16 + 2 * y] = sf_bits[c * 16 + 2 * y + 1] = v;
				else
					sf_bits[c * 16 + y] = v;
			}
		}
		font_h = twice ? 16 : 8;
		font_asc = twice ? 13 : 6;
		return 1;
	}
	return 0;
}
#endif

#ifdef MACPLUS
#ifdef SE30
/* (the ROM mapped from /dev/mem at its physical address, as stage 2 says:
 * a megabyte -- the SE/30's 256 KB mirrored, BMOW's larger) */
static const u8 *rom_base;
#define ROM_BASE	rom_base
#ifdef __powerpc__
#define ROM_SIZE	0x400000UL	/* (the PowerPC card's own ROM: 4 MB, its
					 * FONT 12 past the first) */
#else
#define ROM_SIZE	0x100000UL
#endif
#else
#define ROM_BASE	((const u8 *)0x400000)
/* (the Plus's ROM is 128 KB; the SE's and the Classic's (version word not
 * 0x0075) 256 and 512, their resources' data reaching past 128 KB) */
#define ROM_SIZE	((ROM_BASE[8] << 8 | ROM_BASE[9]) == 0x0075 ? 0x20000UL : 0x40000UL)
#endif

static unsigned rd16(const u8 *p) { return p[0] << 8 | p[1]; }

/* the Mac, from its ROM: the Plus's version word 0x0075; the SE's and the
 * Classic's 0x0276, the Classic's ROM 512 KB (its second 256 KB not the
 * first again, as the SE's mirror is) */
#ifdef SE30
/* the Mac, as the kernel's /proc/hardware says ("Model: Macintosh SE/30") */
static const char *mac_model(void)
{
	static char m[48];
	char b[512], *p;
	int fd = open("/proc/hardware", O_RDONLY), n;

	strcpy(m, "Macintosh");
	if (fd < 0)
		return m;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	b[n > 0 ? n : 0] = 0;
	if ((p = strstr(b, "Model:"))) {
		for (p += 6; *p == ' ' || *p == '\t'; p++)
			;
		for (n = 0; p[n] && p[n] != '\n' && n < (int)sizeof(m) - 1; n++)
			m[n] = p[n];
		m[n] = 0;
	}
	return m;
}

/* the ROM: its physical address from nugget.rom= (hex), mapped */
static void rom_map(void)
{
	char b[512], *p;
	int fd = open("/proc/cmdline", O_RDONLY), n;
	unsigned long a = 0;
	void *m;

	if (fd < 0)
		return;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	b[n > 0 ? n : 0] = 0;
	if (!(p = strstr(b, "nugget.rom=")))
		return;
	a = strtoul(p + 11, NULL, 16);
	if (!a || (fd = open("/dev/mem", O_RDONLY)) < 0)
		return;
	m = mmap(0, ROM_SIZE, PROT_READ, MAP_SHARED, fd, a);
	close(fd);
	if (m != MAP_FAILED)
		rom_base = m;
}
#else
static const char *mac_model(void)
{
	if (rd16(ROM_BASE + 8) == 0x0075)
		return "Macintosh Plus";
	return memcmp(ROM_BASE, ROM_BASE + 0x40000, 64) ? "Macintosh Classic" : "Macintosh SE";
}
#endif
static unsigned long rd32(const u8 *p) { return (unsigned long)rd16(p) << 16 | rd16(p + 2); }

/* FONT 12 in the ROM: its data, or NULL */
static const u8 *rom_font(void)
{
	const u8 *r = ROM_BASE, *map, *tl, *e;
	unsigned long m;
	int nt, i, j;

	if (!r)				/* (the SE/30's: not mapped) */
		return NULL;
	m = rd32(r + 0x1a);		/* the resource map's offset */

	if (m < 0x100 || m + 4 + 32 > ROM_SIZE)
		return NULL;
	if (rd16(r + 8) >= 0x0300) {
		/*
		 * The 32-bit clean ROMs' (the IIci's and IIsi's, 0x067C -- and
		 * so BMOW's SE/30 ROM, made from them): not a resource map but
		 * a list -- at m the first entry's offset; each entry its
		 * machines (8 bytes), the next's offset, its data's, its type
		 * and ID. Chicago 12: FONT 12, as in the older ROMs' map.
		 */
		unsigned long o = rd32(r + m);

		for (i = 0; i < 4096 && o >= 0x100 && o + 24 <= ROM_SIZE; i++) {
			e = r + o;
			if (!memcmp(e + 16, "FONT", 4) && rd16(e + 20) == 12) {
				unsigned long d = rd32(e + 12);

				return d + 26 < ROM_SIZE ? r + d : NULL;
			}
			o = rd32(e + 8);
		}
		return NULL;
	}
	map = r + m + 4;
	tl = map + rd16(map + 24);		/* the type list */
	if (tl < r || tl + 2 > r + ROM_SIZE)
		return NULL;
	nt = rd16(tl) + 1;
	for (i = 0; i < nt && i < 64; i++) {
		const u8 *t = tl + 2 + 8 * i;

		if (t + 8 > r + ROM_SIZE || memcmp(t, "FONT", 4))
			continue;
		for (j = 0; j <= (int)rd16(t + 4); j++) {
			unsigned long d;

			e = tl + rd16(t + 6) + 12 * j;
			if (e + 8 > r + ROM_SIZE || rd16(e) != 12)
				continue;
			d = rd32(e + 4) & 0xffffff;
			return d + 26 < ROM_SIZE ? r + d : NULL;
		}
	}
	return NULL;
}

static int sysfont_chicago(void)
{
	const u8 *f = rom_font(), *bits, *loc, *ow;
	int fc, lc, h, rw, kern, c, y, x;

	if (!f)
		return 0;
	fc = rd16(f + 2);
	lc = rd16(f + 4);
	kern = (short)rd16(f + 8);
	h = rd16(f + 14);
	rw = rd16(f + 24);
	if (fc > CH_FIRST || lc < CH_FIRST + CH_COUNT - 1 || h > 16 || h < 8 || rw < 1)
		return 0;
	bits = f + 26;
	loc = bits + rw * 2 * h;
	ow = loc + 2 * (lc - fc + 3);
	if (ow + 2 * (lc - fc + 3) > ROM_BASE + ROM_SIZE || !sf_alloc())
		return 0;
	for (c = 0; c < CH_COUNT; c++) {
		int i = CH_FIRST + c - fc, owv, x0, x1, off, wid;

		if (rd16(ow + 2 * i) == 0xffff)
			i = lc - fc + 1;
		owv = rd16(ow + 2 * i);
		x0 = rd16(loc + 2 * i);
		x1 = rd16(loc + 2 * i + 2);
		off = (owv >> 8) + kern;
		wid = owv & 0xff;
		if (wid > 16)
			wid = 16;
		sf_w[c] = wid;
		for (y = 0; y < h; y++) {
			u16 v = 0;

			for (x = x0; x < x1; x++) {
				int px = off + x - x0;

				if (px >= 0 && px < 16 && (bits[y * rw * 2 + x / 8] >> (7 - x % 8) & 1))
					v |= 0x8000 >> px;
			}
			sf_bits[c * 16 + y] = v;
		}
	}
	font_h = h;
	font_asc = rd16(f + 18);
	return 1;
}
#endif

static int ch_index(u8 c)
{
	return c >= CH_FIRST && c < CH_FIRST + CH_COUNT ? c - CH_FIRST : '?' - CH_FIRST;
}

static int text_w(const char *s, int n)
{
	int w = 0;

	while (n-- > 0 && *s)
		w += sf_w[ch_index(*s++)];
	return w;
}

static int str_w(const char *s) { return text_w(s, strlen(s)); }

#ifdef COLOR8
/* a rounded rectangle's outline in c (its corners a pixel in) */
static void rrect_c(int x, int y, int w, int h, pix c)
{
	fill_c(x + 2, y, x + w - 2, y + 1, c);
	fill_c(x + 2, y + h - 1, x + w - 2, y + h, c);
	fill_c(x, y + 2, x + 1, y + h - 2, c);
	fill_c(x + w - 1, y + 2, x + w, y + h - 2, c);
	fill_c(x + 1, y + 1, x + 2, y + 2, c);
	fill_c(x + w - 2, y + 1, x + w - 1, y + 2, c);
	fill_c(x + 1, y + h - 2, x + 2, y + h - 1, c);
	fill_c(x + w - 2, y + h - 2, x + w - 1, y + h - 1, c);
}

/* a push button in color: rounded, a raised face (down: pressed in, its
 * words white), the default ringed; grayed (en 0): its words gray */
static int aqua_button(int x, int y, int w, int h, const char *t, int def, int down, int en);

static void button8(int x, int y, int w, int h, const char *t, int def, int down, int en)
{
	pix f = down ? C_SHAD : C_FACE, lt = down ? C_DARK : C_WHITE, sh = down ? C_MID : C_SHAD;

	if (aqua_button(x, y, w, h, t, def, down, en))	/* (OS-EX's: Aqua's) */
		return;
	fill_c(x + 2, y + 2, x + w - 2, y + h - 2, f);
	fill_c(x + 2, y + 1, x + w - 2, y + 2, lt);
	fill_c(x + 1, y + 2, x + 2, y + h - 2, lt);
	fill_c(x + 2, y + h - 2, x + w - 2, y + h - 1, sh);
	fill_c(x + w - 2, y + 2, x + w - 1, y + h - 2, sh);
	rrect_c(x, y, w, h, en ? C_BLACK : C_SHAD);
	if (def) {
		rrect_c(x - 3, y - 3, w + 6, h + 6, C_SHAD);
		rrect_c(x - 4, y - 4, w + 8, h + 8, C_DARK);
	}
	text_ink(x + (w - str_w(t)) / 2, y + (h - font_h) / 2, t,
		 !en ? C_SHAD : down ? C_WHITE : C_BLACK);
}
#endif


#ifdef ROMBENCH
static int topaz_off;
#endif
#ifdef AMIGA
/* Topaz, wholly showing: 8 wide, each row twice (sysfont_topaz) -- a
 * character at a time down the screen, each pair of rows looked up and
 * shifted once (text_row's way was 0.6 ms a character, this is a fifth) */
__attribute__((optimize("O2"), noinline))
static void text_topaz(u8 *d, const char *s, int n, int sh, int white)
{
	long st = stride;

	for (; n-- > 0 && *s; s++, d++) {
		const u16 *g = sf_bits + ch_index(*s) * 16;
		u8 *p = d;
		short k;

		for (k = 7; k >= 0; k--) {
			u16 v = *g;
			u8 lo;

			g += 2;
			if (!v) {
				p += 2 * st;
				continue;
			}
			v >>= sh;
			lo = v;
			v >>= 8;
			if (white) {
				v = ~v, lo = ~lo;
				p[0] &= (u8)v, p[1] &= lo;
				p += st;
				p[0] &= (u8)v, p[1] &= lo;
			} else {
				p[0] |= (u8)v, p[1] |= lo;
				p += st;
				p[0] |= (u8)v, p[1] |= lo;
			}
			p += st;
		}
	}
}
#endif

/* n characters of s at x, its top at y, in BLACK or WHITE (only the
 * glyphs' own pixels: the ground's what's there) */
static void text_n(int x, int y, const char *s, int n, int color)
{
	int w = text_w(s, n), r0, r1;

	/* (cut by the clip's side: the glyphs wholly showing through the fast
	 * way below, the one or two cut, slowly) */
	r0 = max(0, clip.y0 - y);
	r1 = min(font_h, clip.y1 - y);
	if (r0 >= r1 || x >= clip.x1 || x + w + 16 <= clip.x0)
		return;
	if ((x < clip.x0 || x < 0 || x + w > clip.x1) && n > 1) {
		int k = 0, gx = x;
		const char *p = s;

		/* (one glyph at a time: each as the whole string would be) */
		for (; k < n && *p; k++, p++) {
			int cw = sf_w[ch_index(*p)];

			if (gx + cw > clip.x0 - 16 && gx < clip.x1)
				text_n(gx, y, p, 1, color);
			gx += cw;
		}
		return;
	}
	/* all of it showing (nearly always): a row of the whole string at a
	 * time, the glyphs' bits gathered and put a byte at a time */
	if (x >= clip.x0 && x >= 0 && x + w + 16 <= surf_w && x + w <= clip.x1) {
		const u16 *gp[64];
		u8 wd[64];
		int r, m = 0;
		const char *q = s;

		/* (by hand, text_row: each glyph's bits and width looked up once
		 * for the string, not on each of its rows) */
#ifdef AMIGA
		if (
#ifdef ROMBENCH
		    !topaz_off &&
#endif
		    font_h == 16 && r0 == 0 && r1 == 16 && sf_w[0] == 8) {
			text_topaz(fb + (long)y * stride + (x >> 3), s, n, x & 7, color == WHITE);
			return;
		}
#endif
		for (r = n; r-- > 0 && *q && m < 64; q++, m++) {
			int c = ch_index(*q);

			gp[m] = sf_bits + c * 16;
			wd[m] = sf_w[c];
		}
#ifndef NATIVE
		if (!(r >= 0 && *q)) {		/* (all of it: under 64) */
			for (r = r0; r < r1; r++)
				text_row(fb + (y + r) * stride + (x >> 3), gp, wd, m, x & 7, r * 2,
					 color == WHITE);
			return;
		}
#endif
		for (r = r0; r < r1; r++) {
			pixb *row = fb + (y + r) * stride + (x >> 3);
			unsigned long acc = 0;
			int nb = x & 7, k;
			const char *p = s;

			for (k = n; k-- > 0 && *p; p++) {
				int c = ch_index(*p);

				acc |= ((unsigned long)sf_bits[c * 16 + r] << 16) >> nb;
				nb += sf_w[c];
				while (nb >= 8) {
					if (color == WHITE)
						b_clr(row, (u8)(acc >> 24));
					else
						b_or(row, (u8)(acc >> 24));
					row++;
					acc <<= 8;
					nb -= 8;
				}
			}
			/* (what's left: the last glyph's, past its advance too) */
			for (k = 0; k < 3 && acc; k++) {
				if (color == WHITE)
					b_clr(row, (u8)(acc >> 24));
				else
					b_or(row, (u8)(acc >> 24));
				row++;
				acc <<= 8;
			}
		}
		return;
	}
	for (; n-- > 0 && *s; s++) {
		int c = ch_index(*s), r;

		if (x < clip.x1 && x + sf_w[c] > clip.x0 && y < clip.y1 && y + font_h > clip.y0)
			for (r = 0; r < font_h; r++)
				put_bits(x, y + r, sf_bits[c * 16 + r], 16, color == WHITE ? P_CLR : P_SET);
		x += sf_w[c];
	}
}

static void text(int x, int y, const char *s, int color)
{
	text_n(x, y, s, strlen(s), color);
}

/* ---- text boxes: their editing nugfield.c's (the SDK's apps' too), drawn
 * by nugtbox.c ---- */

#include "nugapp/nugfield.c"
#include "nugapp/nugtbox.c"

/* the fixed font (the terminal's, NugMon's, the tiles'): 6x13, a cell
 * painted (black on white, or inverted) */
#define FW	6
#define FH	13

/* (a terminal's cells: on the color desktop its font's size, NugTerm
 * Settings' -- 6x13 drawn as everything else's, by frow; 7x14, 8x16, and
 * 6x13 and 8x16 twice the size, by tfrow) */
#ifdef COLOR8
#include "font7x14.h"
#include "font8x16.h"
static int nt_font;
static const struct nt_font {
	const u8 *g;
	u8 w, h, sc;
	const char *name;
} nt_fonts[5] = {
	{ font6x13, 6, 13, 1, "Small" }, { font7x14, 7, 14, 1, "Medium" }, { font8x16, 8, 16, 1, "Large" },
	{ font6x13, 6, 13, 2, "Larger" }, { font8x16, 8, 16, 2, "Largest" } };
#define NT_FONTS	5
#define TFW		(nt_fonts[nt_font].w * nt_fonts[nt_font].sc)
#define TFH		(nt_fonts[nt_font].h * nt_fonts[nt_font].sc)
#else
#define TFW		FW
#define TFH		FH
#endif

/* (a terminal's cells: bit 7 bold -- drawn twice, a pixel apart. frow and
 * glyph look at it only while this is set: elsewhere such a byte's no
 * glyph, a blank) */
/* a cell's look, past its character (rev[][]): reverse (bit 0) -- on the
 * color desktop also its colors, the palette's (nugpal8.h): the text's in
 * bits 8-15 (bit 16: one set), the background's in 17-24 (bit 25) */
#ifdef COLOR8
typedef u32 tattr;
#define TA_FG(c)	(0x10000u | (u32)(c) << 8)
#define TA_BG(c)	(0x2000000u | (u32)(c) << 17)
#define TA_FGM		0x1FF00u
#define TA_BGM		0x3FE0000u
#define NPAR		16
#else
typedef u8 tattr;
#define NPAR		4
#endif

#ifdef COLOR8
#include "nugpal8.h"
/*
 * NugTerm in color (the color desktop's): ANSI's 16 colors and xterm's 256
 * as the palette's (its first 16 the console's, VGA's order: ANSI's 1, red,
 * is its 4), and the shades a translucent terminal's background is made
 * of -- the desktop's picture darkened under white on black, lightened
 * under black on white: each color's nearest, worked out once.
 */
static u8 ansi_tab[256], shade_dk[256], shade_lt[256];
#define ansi8(n)	ansi_tab[(n) & 255]
static int nt_see = 5;		/* (Translucent's: how much of the desktop shows, 0-10:
				 * 10% to 70% of it -- 5, 30%: as it was) */

/* (shade_dk, shade_lt: the desktop seen through nt_see's much) */
static void term_shades(void)
{
	int i, a = 10 + 6 * nt_see;

	for (i = 0; i < 256; i++) {
		int r, g, b;

		pal8(i, &r, &g, &b);
		shade_dk[i] = pal8_near(r * a / 100, g * a / 100, b * a / 100);
		shade_lt[i] = pal8_near(255 - (255 - r) * a / 100, 255 - (255 - g) * a / 100,
					255 - (255 - b) * a / 100);
	}
}

static void term_colors_init(void)
{
	static const u8 vga[8] = { 0, 4, 2, 6, 1, 5, 3, 7 }, lv[6] = { 0, 95, 135, 175, 215, 255 };
	int i;

	for (i = 0; i < 16; i++)
		ansi_tab[i] = vga[i & 7] | (i & 8);
	for (i = 16; i < 232; i++)
		ansi_tab[i] = pal8_near(lv[(i - 16) / 36], lv[(i - 16) / 6 % 6], lv[(i - 16) % 6]);
	for (i = 232; i < 256; i++)
		ansi_tab[i] = pal8_near(8 + 10 * (i - 232), 8 + 10 * (i - 232), 8 + 10 * (i - 232));
	term_shades();
}

static const tattr *frow_ta;	/* (the cells' colors, frow's: term_row's) */
#endif
static u8 frow_bold;

static void glyph(int x, int y, u8 c, int inv)
{
	const u8 *g;
	int r, b = 0;

	if (x >= clip.x1 || x + FW <= clip.x0 || y >= clip.y1 || y + FH <= clip.y0)
		return;
	if (frow_bold && (c & 0x80))
		b = 1, c &= 0x7f;
	if (c < 32 || c > 126)
		c = ' ';
	g = font6x13 + FH * (c - 32);
	for (r = 0; r < FH; r++) {
		u8 v = b ? (g[r] | g[r] >> 1) & 0xfc : g[r];

		put_bits(x, y + r, (u16)(inv ? ~v : v) << 8, FW, P_COPY);
	}
}

/*
 * n cells of the fixed font in a row, opaque (inv: white on black): when
 * all of it shows, each scanline of the row gathered and put a byte at a
 * time (a glyph at a time was most of a terminal's or NugEdit's drawing)
 */
/* a cell's glyph in font6x13 (a space for what it hasn't) */
static int cell_glyph(char ch)
{
	u8 c = ch;

	return c < 32 || c > 126 ? 0 : c - 32;
}

/*
 * A terminal's background seen through (Translucent Background): its
 * shade, and the desktop behind it -- its picture, or its pattern, lined up
 * with the screen -- a quarter of whose pixels show: of white on black,
 * the desktop's white ones on a grid of dots; of black on white, its black
 * ones. Its letters solid, a line round each (the shade's: black round
 * white, white round black), to be read over the picture. frow_glass:
 * 1 white on black, 2 black on white, 0 not (terminal rows' alone).
 */
static u8 frow_glass;
static long long glass_at;	/* (a terminal seen through: its last redrawn whole) */
static int glass_due;		/* (and one waits: the loop back soon, for it) */
#define TCOLS_MAX	110		/* (a terminal's columns, at most: TCOLS) */

/* (the grid: white on black's an eighth of the pixels -- darker, the
 * user's choice; black on white's a quarter) */
#define GLASS_GRID(y, dark)	((dark) ? ((y) & 1 ? 0 : (y) & 2 ? 0x22 : 0x88) : ((y) & 1 ? 0x22 : 0x88))

static u8 glass_bg(int y, int bx, int dark)
{
	u8 w, g = GLASS_GRID(y, dark);

#ifdef WALLPICS
	w = desk_pic ? desk_pic[y * STRIDE + bx] : desk_pat[y & 7];
#else
	w = desk_pat[y & 7];
#endif
	return dark ? (u8)~(~w & g) : (u8)(w & g);
}

/* (byte bx's bits from x0 to x1) */
static u8 bits_in(int bx, int x0, int x1)
{
	int lo = max(x0, bx * 8), hi = min(x1, bx * 8 + 8);

	return lo >= hi ? 0 : (u8)((0xff >> (lo - bx * 8)) & (0xff << (bx * 8 + 8 - hi)));
}

/* (x0, y0 to x1, y1 in the clip: the background alone) */
#ifdef COLOR8
/* (in color: the desktop's pixel at x, y -- its picture, or its pattern's) */
static u8 glass_back8(int x, int y)
{
	if (DESK8)
		return desk_pic8[(long)y * SW + x];
	if (desk_is_gray())
		return C_GRAY;
	if (desk_c8)
		return desk_pat8[(y & 7) * 8 + (x & 7)];
	return desk_pat[y & 7] & (0x80 >> (x & 7)) ? C_BLACK : C_WHITE;
}
#endif

static void glass_fill(int x0, int y0, int x1, int y1, int dark)
{
	int y, bx;

	x0 = max(x0, max(clip.x0, 0)), x1 = min(x1, min(clip.x1, surf_w));
	y0 = max(y0, clip.y0), y1 = min(y1, clip.y1);
#ifdef COLOR8	/* (the desktop darkened, or lightened, under it: a tint, not dots) */
	for (y = y0; y < y1 && x0 < x1; y++) {
		u8 *d = fb[y * stride].p;
		const u8 *sh = dark ? shade_dk : shade_lt;
		int x;

		if (DESK8) {	/* (the picture's row, straight: no call a pixel) */
			const u8 *s = desk_pic8 + (long)y * SW;

			for (x = x0; x < x1; x++)
				d[x] = sh[s[x]];
		} else if (desk_is_gray())
			memset(d + x0, sh[C_GRAY], x1 - x0);
		else
			for (x = x0; x < x1; x++)
				d[x] = sh[glass_back8(x, y)];
	}
	(void)bx;
	return;
#endif
	for (y = y0; y < y1 && x0 < x1; y++)
		for (bx = x0 >> 3; bx <= (x1 - 1) >> 3; bx++) {
			u8 m = bits_in(bx, x0, x1);
			pixb *p = fb + y * stride + bx;

			b_put(p, m, glass_bg(y, bx, dark));
		}
}

/*
 * (The font's glyphs made ready, once, at the first: [0] each bold, [1] the
 * line round each, [2] round each bold -- 95 glyphs of FH rows each, as
 * font6x13. Not worked out each cell each scanline: that was 2.5 s a
 * terminal's redraw in MAME.)
 */
static u8 *glass_tab;

static int glass_tables(void)
{
	int c, r, k;

	if (glass_tab)
		return 1;
	if (!(glass_tab = malloc(3 * 95 * FH)))
		return 0;
	for (k = 0; k < 2; k++)
		for (c = 0; c < 95; c++)
			for (r = 0; r < FH; r++) {
				const u8 *f = font6x13 + FH * c;
				u8 g = f[r], gu = r ? f[r - 1] : 0, gd = r < FH - 1 ? f[r + 1] : 0, h;

				if (k) {
					g = (g | g >> 1) & 0xfc;
					gu = (gu | gu >> 1) & 0xfc;
					gd = (gd | gd >> 1) & 0xfc;
					glass_tab[FH * c + r] = g;
				}
				h = g | gu | gd;
				glass_tab[(1 + k) * 95 * FH + FH * c + r] = (h | h >> 1 | h << 1) & 0xfc;
			}
	return 1;
}

/* (n cells at x, y over the background: each scanline's letters and their
 * lines gathered a byte at a time -- four cells three bytes, as frow's --
 * then put over the background, the desktop's bytes read along the row) */
#ifdef COLOR8
/* (in color: each pixel the cell's letter's color, the line round it the
 * shade's own -- black round white text -- or the desktop's tinted, or
 * the cell's background color, solid, if it has one) */
static void glass_row8(int x, int y, const char *t, int n, int dark)
{
	int r, r0 = max(0, clip.y0 - y), r1 = min(FH, clip.y1 - y), k;
	int x0 = max(x, max(clip.x0, 0)), x1 = min(x + n * FW, min(clip.x1, surf_w));
	const u8 *sh = dark ? shade_dk : shade_lt;
	u8 dfg = dark ? C_WHITE : C_BLACK, line = dark ? C_BLACK : C_WHITE;

	if (x0 >= x1 || n > TCOLS_MAX || !glass_tables())
		return;
	for (k = 0; k < n; k++) {
		u8 c = t[k];
		int b = frow_bold && (c & 0x80), gi, cx = x + k * FW, px;
		tattr a = frow_ta ? frow_ta[k] : 0;
		u8 fg = a & 0x10000u ? (u8)(a >> 8) : dfg, bg = (u8)(a >> 17);
		int hasbg = (a & 0x2000000u) != 0;
		const u8 *g, *h;

		if (cx + FW <= x0 || cx >= x1)
			continue;
		if (frow_bold)
			c &= 0x7f;
		gi = FH * cell_glyph(c);
		g = b ? glass_tab + gi : font6x13 + gi;
		h = glass_tab + (b ? 2 : 1) * 95 * FH + gi;
		for (r = r0; r < r1; r++) {
			int yy = y + r, p0 = max(0, x0 - cx), p1 = min(FW, x1 - cx);
			u8 *d = fb[yy * stride].p + cx, gr = g[r], hr = h[r];
			const u8 *bk = DESK8 ? desk_pic8 + (long)yy * SW + cx : NULL;

			for (px = p0; px < p1; px++) {
				u8 m = 0x80 >> px;

				d[px] = gr & m ? fg : hasbg ? bg : hr & m ? line :
					sh[bk ? bk[px] : glass_back8(cx + px, yy)];
			}
		}
	}
}
#endif

static void glass_row(int x, int y, const char *t, int n, int dark)
{
	u8 gb[(TCOLS_MAX * FW) / 8 + 4], hb[(TCOLS_MAX * FW) / 8 + 4];
	const u8 *gp[TCOLS_MAX], *hp[TCOLS_MAX];
	int r, r0 = max(0, clip.y0 - y), r1 = min(FH, clip.y1 - y), k, i, nbytes;
	int x0 = max(x, max(clip.x0, 0)), x1 = min(x + n * FW, min(clip.x1, surf_w)), bx0 = x >> 3;

	if (x0 >= x1 || n > TCOLS_MAX || !glass_tables())
		return;
	for (k = 0; k < n; k++) {	/* (each cell's glyph and line, at row 0) */
		u8 c = t[k];
		int b = frow_bold && (c & 0x80), gi;

		if (frow_bold)
			c &= 0x7f;
		gi = FH * cell_glyph(c);
		gp[k] = b ? glass_tab + gi : font6x13 + gi;
		hp[k] = glass_tab + (b ? 2 : 1) * 95 * FH + gi;
	}
	nbytes = ((x & 7) + n * FW + 7) >> 3;
	for (r = r0; r < r1; r++) {
		int yy = y + r;
		u8 grid = GLASS_GRID(yy, dark), pat = desk_pat[yy & 7];
		pixb *d = fb + yy * stride + bx0;
#ifdef WALLPICS
		const u8 *wall = desk_pic ? desk_pic + yy * STRIDE + bx0 : NULL;
#else
		const u8 *wall = NULL;
#endif

		k = 0, i = 0;
		if (!(x & 7))		/* (on a byte: four cells, three bytes) */
			for (; k + 4 <= n; k += 4, i += 3) {
				u8 g0 = gp[k][r], g1 = gp[k + 1][r], g2 = gp[k + 2][r], g3 = gp[k + 3][r];
				u8 h0 = hp[k][r], h1 = hp[k + 1][r], h2 = hp[k + 2][r], h3 = hp[k + 3][r];

				gb[i] = g0 | g1 >> 6, gb[i + 1] = g1 << 2 | g2 >> 4, gb[i + 2] = g2 << 4 | g3 >> 2;
				hb[i] = h0 | h1 >> 6, hb[i + 1] = h1 << 2 | h2 >> 4, hb[i + 2] = h2 << 4 | h3 >> 2;
			}
		{			/* (the rest: shifted in) */
			unsigned long ag = 0, ah = 0;
			int nb = (x + k * FW) & 7;

			for (; k < n; k++) {
				ag |= ((unsigned long)gp[k][r] << 24) >> nb;
				ah |= ((unsigned long)hp[k][r] << 24) >> nb;
				nb += FW;
				while (nb >= 8) {
					gb[i] = ag >> 24, hb[i++] = ah >> 24;
					ag <<= 8, ah <<= 8;
					nb -= 8;
				}
			}
			if (nb)
				gb[i] = ag >> 24, hb[i++] = ah >> 24;
		}
		for (k = 0; k < nbytes; k++) {
			int bx = bx0 + k;
			u8 w = wall ? wall[k] : pat, bg, v, m;

			m = bx * 8 >= x0 && bx * 8 + 8 <= x1 ? 0xff : bits_in(bx, x0, x1);
			if (!m)
				continue;
			bg = dark ? (u8)~(~w & grid) : (u8)(w & grid);
			v = dark ? (u8)((bg | hb[k]) & ~gb[k]) : (u8)((bg & ~hb[k]) | gb[k]);
			b_put(&d[k], m, v);
		}
	}
}

static void frow(int x, int y, const char *t, int n, int inv)
{
#ifdef KEYLOG
	{ extern int kl_frows; kl_frows++; }
#endif
	int r, k, r0, r1, k0, k1, cx0, cx1;

	if (n <= 0)
		return;
	if (frow_glass) {
#ifdef COLOR8
		glass_row8(x, y, t, n, frow_glass == 1);
#else
		glass_row(x, y, t, n, frow_glass == 1);
#endif
		return;
	}
	/*
	 * Blanks at the end: a fill, not glyphs (a terminal's first draw was
	 * ~1,300 blank cells, glyph by glyph: 0.7 s in MAME, over a second on
	 * the Plus; a line of text ends in blanks too).
	 */
	for (k = n; k > 0 && t[k - 1] == ' '; k--)
		;
	if (n - k >= 4) {
		fill(x + k * FW, y, x + n * FW, y + FH, inv ? BLACK : WHITE);
		n = k;
		if (!n)
			return;
	}
	/* (clipped: the scanlines showing, and the cells wholly showing
	 * gathered as below; only a cell cut by the clip's side, slowly) */
	r0 = max(0, clip.y0 - y);
	r1 = min(FH, clip.y1 - y);
	cx0 = max(clip.x0, 0);
	cx1 = min(clip.x1, surf_w);
	if (r0 >= r1 || x >= cx1 || x + n * FW <= cx0)
		return;
	k0 = x >= cx0 ? 0 : (cx0 - x + FW - 1) / FW;
	k1 = x + n * FW <= cx1 ? n : (cx1 - x) / FW;
	if (k0 > 0)
		glyph(x + (k0 - 1) * FW, y, t[k0 - 1], inv);
	if (k1 < n && k1 >= k0)
		glyph(x + k1 * FW, y, t[k1], inv);
	if (k1 <= k0)
		return;
	x += k0 * FW;
	t += k0;
	n = k1 - k0;
	/* on a byte (a terminal's rows are): four cells are three bytes, put
	 * as they are, a group of four at a time down its scanlines */
	if (!(x & 7) && n >= 4) {
		u8 im = inv ? 0xff : 0;
		pixb *col = fb + (y + r0) * stride + (x >> 3);
		int m = n & ~3;

		for (k = 0; k < m && frow_bold; k += 4, col += 3) {	/* (bold cells among them) */
			const u8 *a = font6x13 + FH * cell_glyph(t[k] & 0x7f) + r0;
			const u8 *b = font6x13 + FH * cell_glyph(t[k + 1] & 0x7f) + r0;
			const u8 *c = font6x13 + FH * cell_glyph(t[k + 2] & 0x7f) + r0;
			const u8 *d = font6x13 + FH * cell_glyph(t[k + 3] & 0x7f) + r0;
			u8 ba = (signed char)t[k] >> 7, bb = (signed char)t[k + 1] >> 7, bc = (signed char)t[k + 2] >> 7,
			   bd = (signed char)t[k + 3] >> 7;
			pixb *p = col;

			for (r = r0; r < r1; r++, p += stride, a++, b++, c++, d++) {
				u8 g0 = ((*a | (*a >> 1 & ba)) ^ im) & 0xfc, g1 = ((*b | (*b >> 1 & bb)) ^ im) & 0xfc;
				u8 g2 = ((*c | (*c >> 1 & bc)) ^ im) & 0xfc, g3 = ((*d | (*d >> 1 & bd)) ^ im) & 0xfc;

				b_set(&p[0], g0 | g1 >> 6);
				b_set(&p[1], g1 << 2 | g2 >> 4);
				b_set(&p[2], g2 << 4 | g3 >> 2);
			}
		}
		for (k = 0; k < m && !frow_bold; k += 4, col += 3) {
			const u8 *a = font6x13 + FH * cell_glyph(t[k]) + r0;
			const u8 *b = font6x13 + FH * cell_glyph(t[k + 1]) + r0;
			const u8 *c = font6x13 + FH * cell_glyph(t[k + 2]) + r0;
			const u8 *d = font6x13 + FH * cell_glyph(t[k + 3]) + r0;
			pixb *p = col;

			for (r = r0; r < r1; r++, p += stride) {
				u8 g0 = (*a++ ^ im) & 0xfc, g1 = (*b++ ^ im) & 0xfc;
				u8 g2 = (*c++ ^ im) & 0xfc, g3 = (*d++ ^ im) & 0xfc;

				b_set(&p[0], g0 | g1 >> 6);
				b_set(&p[1], g1 << 2 | g2 >> 4);
				b_set(&p[2], g2 << 4 | g3 >> 2);
			}
		}
		x += m * FW;
		t += m;
		n -= m;
	}
	if (n <= 0)
		return;
	for (r = r0; r < r1; r++) {
		pixb *p = fb + (y + r) * stride + (x >> 3);
		int nb = x & 7;
#ifdef NATIVE		/* (the first byte's pixels before x kept: a mask, not read) */
		u8 fm = 0xff >> nb;
		unsigned long acc = 0;
#else
		unsigned long acc = nb ? (unsigned long)(*p & (0xff << (8 - nb))) << 24 : 0;
#endif

		for (k = 0; k < n; k++) {
			u8 c = t[k], g, b = frow_bold && (c & 0x80);

			if (b)
				c &= 0x7f;
			if (c < 32 || c > 126)
				c = ' ';
			g = font6x13[FH * (c - 32) + r];
			if (b)
				g = (g | g >> 1) & 0xfc;
			if (inv)
				g = ~g & 0xfc;
			acc |= ((unsigned long)g << 24) >> nb;
			nb += FW;
			while (nb >= 8) {
#ifdef NATIVE
				b_put(p, fm, acc >> 24);
				p++;
				fm = 0xff;
#else
				*p++ = acc >> 24;
#endif
				acc <<= 8;
				nb -= 8;
			}
		}
#ifdef NATIVE
		if (nb)
			b_put(p, fm & (u8)(0xff << (8 - nb)), acc >> 24);
#else
		if (nb)
			*p = (u8)(acc >> 24) | (*p & (0xff >> nb));
#endif
	}
}

/*
 * n of the fixed font's glyphs in a row, transparent: only their black
 * pixels set (or, set 0, cleared to white) -- an app's text over what's
 * there (FrogSurf's page). Each glyph's scanline shifted to where it goes
 * and put in two bytes, its cells wholly in the clip; a cell cut by it,
 * slowly (each scanline of each glyph a put_bits was most of a page's
 * drawing: 1.7 s for FrogSurf's About page in MAME).
 */
static void gtext(int x, int y, const char *t, int n, int set)
{
	int r, k, r0 = max(0, clip.y0 - y), r1 = min(FH, clip.y1 - y);
	int cx0 = max(clip.x0, 0), cx1 = min(clip.x1, surf_w);

	if (n <= 0 || r0 >= r1)
		return;
	for (k = 0; k < n; k++, x += FW) {
		const u8 *g = font6x13 + FH * cell_glyph(t[k]) + r0;
		int sh = x & 7;
		pixb *p = fb + (y + r0) * stride + (x >> 3);

		if (t[k] == ' ' || x + FW <= cx0 || x >= cx1)
			continue;
		if (x < cx0 || x + FW > cx1 || (x >> 3) + 1 >= stride) {	/* (cut: slowly) */
			for (r = r0; r < r1; r++)
				put_bits(x, y + r, (u16)g[r - r0] << 8, FW, set ? P_SET : P_CLR);
			continue;
		}
		for (r = r0; r < r1; r++, p += stride) {
			unsigned int v = (unsigned int)(*g++ & 0xfc) << 8 >> sh;

			if (set) {
				b_or(&p[0], v >> 8);
				b_or(&p[1], v);
			} else {
				b_clr(&p[0], v >> 8);
				b_clr(&p[1], v);
			}
		}
	}
}

static void ftext(int x, int y, const char *s, int n)
{
#ifdef AMIGA
	frow(x, y, s, strnlen(s, n), 0);	/* (4 ms a glyph, one at a time) */
#else
	for (; n-- > 0 && *s; s++, x += FW)
		glyph(x, y, *s, 0);
#endif
}

/* ---- the pointer: a black arrow with a white halo (the Plus desktop's) ---- */

static const u16 arrow_ink[16] = {
	0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00,
	0x7f80, 0x7fc0, 0x7c00, 0x6c00, 0x4600, 0x0600, 0x0300, 0x0000,
};
static const u16 arrow_mask[16] = {
	0xe000, 0xf000, 0xf800, 0xfc00, 0xfe00, 0xff00, 0xff80, 0xffc0,
	0xffe0, 0xffe0, 0xffe0, 0xff00, 0xff00, 0xef80, 0x0f80, 0x0780,
};
#define HOTX	1
#define HOTY	1
/*
 * Over an app's window, where it says (NP_HOT): a pointing hand (over a
 * link, as a browser's), or the I-beam (a field to type in); the desktop
 * changes it as the pointer moves, no app asked each time
 */
static const u16 hand_ink[16] = {
	0x0c00, 0x1200, 0x1200, 0x1200, 0x1380, 0x1270, 0x124c, 0xd24a,
	0x900a, 0x8802, 0x4002, 0x2002, 0x2004, 0x1004, 0x0808, 0x0ff8,
};
static const u16 hand_mask[16] = {
	0x1e00, 0x3f00, 0x3f00, 0x3f80, 0x3ff0, 0x3ffc, 0xfffe, 0xffff,
	0xffff, 0xffff, 0xffff, 0x7fff, 0x7ffe, 0x3ffe, 0x1ffc, 0x1ffc,
};
static const u16 ibeam_ink[16] = {
	0x0c60, 0x0280, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100,
	0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0280, 0x0c60,
};
/* (over the bar between two windows at the screen's sides: left and right,
 * as it's dragged) */
static const u16 lr_ink[16] = {
	0x0000, 0x0000, 0x0280, 0x0280, 0x0280, 0x1290, 0x3298, 0x7efc,
	0x7efc, 0x3298, 0x1290, 0x0280, 0x0280, 0x0280, 0x0000, 0x0000,
};
static const u16 lr_mask[16] = {
	0x0000, 0x07c0, 0x07c0, 0x07c0, 0x3ff8, 0x7ffc, 0xfffe, 0xfffe,
	0xfffe, 0xfffe, 0x7ffc, 0x3ff8, 0x07c0, 0x07c0, 0x07c0, 0x0000,
};
#if !defined(MACPLUS) || defined(SE30)
/* up and down: an app's divider between panes dragged (NugMail's) */
static const u16 ud_ink[16] = {
	0x0000, 0x0180, 0x03c0, 0x07e0, 0x0180, 0x0180, 0x3ffc, 0x0000,
	0x3ffc, 0x0180, 0x0180, 0x07e0, 0x03c0, 0x0180, 0x0000, 0x0000,
};
static const u16 ud_mask[16] = {
	0x03c0, 0x07e0, 0x0ff0, 0x0ff0, 0x0ff0, 0x7ffe, 0x7ffe, 0x7ffe,
	0x7ffe, 0x7ffe, 0x0ff0, 0x0ff0, 0x0ff0, 0x07e0, 0x03c0, 0x0000,
};
#define NPSHAPES	5
#else
#define NPSHAPES	4
#endif
static const struct pshape {
	const u16 *ink, *mask;
	int hx, hy;
} pshapes[NPSHAPES] = {
	{ arrow_ink, arrow_mask, HOTX, HOTY },
	{ hand_ink, hand_mask, 4, 0 },
	{ ibeam_ink, ibeam_ink, 7, 8 },
	{ lr_ink, lr_mask, 7, 7 },
#if NPSHAPES > 4
	{ ud_ink, ud_mask, 7, 7 },
#endif
};
static const struct pshape *pshape = &pshapes[0];

static int mx, my;			/* (the screen's middle at the start: main) */

#ifdef AMIGA
/* the kernel's: a sprite (asm/a500_pointer.h), nothing drawn for it here */
#include <asm/a500_pointer.h>
static struct a500_pointer *ap;
static int ap_moved;			/* (a move of its own: it may be further on by now) */

static void ap_image(void)
{
	ap->hotx = pshape->hx;
	ap->hoty = pshape->hy;
	memcpy(ap->mask, pshape->mask, sizeof(ap->mask));
	memcpy(ap->ink, pshape->ink, sizeof(ap->ink));
	ap->changed = 1;
}

static void ap_open(void)
{
	static struct a500_pointer none;	/* (an older kernel's: no pointer) */
	int fd = open("/dev/pointer", O_RDONLY | O_CLOEXEC);	/* (kept open: closed, it goes) */

	if (fd < 0 || read(fd, &ap, sizeof(ap)) != sizeof(ap))
		ap = &none;
	ap->maxx = SW - 1;
	ap->maxy = SH - 1;
	ap->x = mx;
	ap->y = my;
	ap_image();
}
#endif

#ifdef MACPLUS
/*
 * The kernel draws it, at each vertical blank, unless we're drawing (busy):
 * we set busy before drawing, and take it off the screen first if we'll
 * draw where it is; clear busy when done, and it's back within 16 ms.
 */
static struct macplus_cursor *kc;
static int kc_held;			/* (we hold its busy count: once at most) */
static int kc_user;			/* (ours, not the kernel's: the PowerPC card's) */
#define KC_SHARED	"/tmp/.kcursor"	/* (the PowerPC card's: the page shared, a file) */

/* (ours: drawn where it is now, as the kernel would at the next blank) */
static void kc_tick(void)
{
	if (kc_user && kc && !kc->busy)
		mpc_update(kc);
}
/* (the kernel draws the pointer, over a game's window too: its moves not
 * sent to a game just for it to draw the pointer) */
static int kc_draws(void) { return kc != NULL; }

static void kc_open(void)
{
	struct macplus_cursor *c;
#ifdef SE30
	/* (the SE/30's: macfb's page, mapped -- the first to map it, us, its
	 * owner; the kernel draws the pointer from it at each blank) */
	int fd = open("/dev/kcursor", O_RDWR);
	void *m;

#if defined(COLOR8) && !defined(__m68k__)
	/* (the PowerPC card's: no kernel pointer -- the same, ours, in our
	 * memory: drawn by its own code, macplus_cursor.h's, as we let it go:
	 * kc_tick) */
	if (fd < 0 && (fd = open(KC_SHARED, O_RDWR | O_CREAT | O_TRUNC, 0666)) >= 0) {
		/* (a page in /tmp's tmpfs: its apps that draw on the screen map
		 * it too, the SDK's, and keep off the pointer as on the 68040) */
		if (ftruncate(fd, 4096) < 0 ||
		    (m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) {
			close(fd);
			return;
		}
		c = m;
		kc_user = 1;
	} else
#endif
	{
	if (fd < 0)
		return;
	m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (m == MAP_FAILED) {
		close(fd);
		return;
	}
	c = m;
	}
#else
	int fd = open("/dev/kcursor", O_RDONLY);

	if (fd < 0)
		return;
	if (read(fd, &c, sizeof(c)) != sizeof(c)) {
		close(fd);
		return;
	}
#endif
	fcntl(fd, F_SETFD, FD_CLOEXEC);		/* kept open: closed, it goes */
	mpc_busy(c);
	c->on = 0;
	c->drawn = 0;
	c->x = mx;
	c->y = my;
	c->minx = 0;
	c->miny = 0;
	c->maxx = SW - 1;
	c->maxy = SH - 1;
#ifdef SE30
	c->thresh = 32767;		/* (none: ADB's moves as they come, as before) */
	c->scale = 1;
#else
	c->thresh = 5;			/* (Nano-X's acceleration) */
	c->scale = 3;
#endif
#ifdef COLOR8
	c->depth = 8;			/* (its pitch in bytes, a pixel each) */
	c->ink8 = C_BLACK;
	c->paper8 = C_WHITE;
	c->pitch = STRIDE * 8;
#else
	c->pitch = STRIDE;
#endif
	c->rows = SH;
	c->screen = (u8 *)fb;
	c->h = 16;
	c->hotx = pshape->hx;
	c->hoty = pshape->hy;
	memcpy(c->mask, pshape->mask, sizeof(c->mask));
	memcpy(c->ink, pshape->ink, sizeof(c->ink));
	mpc_preshift(c);
	c->on = 1;
	kc = c;
	mpc_done(c);
	kc_tick();
}
#else
#ifdef AMIGA
static int kc_draws(void) { return 1; }
#else
static int kc_draws(void) { return 0; }	/* (the Lisa: we draw it) */
#endif
#endif

#ifdef COLOR8
static int kc_band;		/* (repaint_'s bands: the kernel's pointer left on) */
#endif
/* ours (no kernel cursor): drawn over the screen, what was under it kept */
static int ptr_on;
static u8 under[16][3];
static u8 under_m[16][3];		/* (its bits we drew: not those over a leased
					 * window, which its app draws) */
static int under_x, under_y;	/* (under_x: its byte's, by 8) */
static int under_px;			/* (its x, to the pixel, as drawn) */

static void scr_touch(struct rect r);	/* (a leased window's: taken back first) */
#if !defined(MACPLUS) || defined(SE30)	/* (the SE/30 too: no kernel pointer) */
static int ptr_leased(void);		/* (the pointer over a leased window: not drawn) */
static u8 ptr_lease_bits(int y, int bx);	/* (a byte's pixels its app draws) */
static int lease_in(struct rect r);	/* (a leased window there at all) */
#endif
#ifdef AMIGA
static struct appc *full_c;
#endif

#ifdef SHADOW
/*
 * What's changed on the picture of the screen since it was last put on
 * the screen (anything drawn there says where first: ptr_hide_r0's): a
 * few rectangles, each one or more changes -- one taking in them all, an
 * outline dragged changed the screen's every row between its sides.
 */
#define NXD	32
static struct rect nxd[NXD];
static int nnxd, nx_all = 1;		/* (nx_all: the first, all of it) */

static long r_area(struct rect r) { return (long)(r.x1 - r.x0) * (r.y1 - r.y0); }
static struct rect r_or(struct rect a, struct rect b)
{
	return R(min(a.x0, b.x0), min(a.y0, b.y0), max(a.x1, b.x1), max(a.y1, b.y1));
}

static void nx_dirty(struct rect r)
{
	int i, best = 0;
	long grow, bg = -1;

	r = r_and(r, R(0, 0, SW, SH));
	if (r_empty(r))
		return;
	for (i = 0; i < nnxd; i++) {
		struct rect u = r_or(nxd[i], r);

		/* (in it, or with it no bigger than the two apart and a little) */
		grow = r_area(u) - r_area(nxd[i]) - r_area(r);
		if (grow <= 4096) {
			nxd[i] = u;
			return;
		}
		if (bg < 0 || grow < bg)
			bg = grow, best = i;
	}
	if (nnxd < NXD)
		nxd[nnxd++] = r;
	else
		nxd[best] = r_or(nxd[best], r);
}
#endif

/* the pointer, if it's in r, taken off (the pointer's own moves: no lease
 * taken back for it) */
static void ptr_hide_r0(struct rect r)
{
#ifdef SHADOW	/* (the screen's picture, whatever fb is now -- a band, a
		 * window's: drawn there, the arrow went into it) */
#define PFB	scr_fb
#else
#define PFB	fb
#endif
	int row, b;

#ifdef SHADOW
	nx_dirty(r);
#endif
#ifdef SHADOW	/* (the pointer's never in the picture: laid over the screen
		 * as it's shown, nx_present's) */
	return;
#else

#ifdef MACPLUS
	if (kc) {
		if (!kc_held) {
			mpc_busy(kc);
			kc_held = 1;
		}
#ifdef COLOR8
		if (kc_band)	/* (a band's: drawn off the screen, the pointer kept
				 * on it -- band_put puts what's new under it) */
			return;
#endif
		if (kc->drawn && !r_empty(r_and(r, R(kc->dx, kc->dy, kc->dx + 24, kc->dy + 16))))
			mpc_erase(kc);
		return;
	}
#endif
#if defined(NATIVE) || defined(AMIGA)	/* (the color desktop's: the kernel's, always) */
	return;
#else
	if (!ptr_on || r_empty(r_and(r, R(under_x, under_y, under_x + 24, under_y + 16))))
		return;
	for (row = 0; row < 16 && under_y + row < SH; row++)
		for (b = 0; b < 3 && (under_x >> 3) + b < SW / 8; b++)	/* (the bytes seen: DAFB's rows are longer) */
			if (under_y + row >= 0 && (under_x >> 3) + b >= 0) {
				u8 *p = &PFB[(under_y + row) * STRIDE + (under_x >> 3) + b], m = under_m[row][b];

				*p = (*p & ~m) | (under[row][b] & m);
			}
	ptr_on = 0;
#endif
#endif
#undef PFB
}

/* about to draw in r: the pointer off it, and any window of an app's that
 * draws there itself taken back from it first */
#if defined(COLOR8) && defined(MACPLUS)
static void vsh_inval(struct rect r);
static int vsh_quiet;		/* (repaint_'s: drawn in bands, put by band_put) */
#endif
static int banding;		/* (below: drawing in a band, not on the screen) */

static void ptr_hide_r(struct rect r)
{
	scr_touch(r);
#if defined(COLOR8) && defined(MACPLUS)
	if (!banding && !vsh_quiet && fb == scr_fb)	/* (drawn on the screen itself) */
		vsh_inval(r);
#endif
	ptr_hide_r0(r);
}

static void ptr_hide(void)
{
	ptr_hide_r(R(0, 0, SW, SH));
}

#if !defined(MACPLUS) || defined(SE30)
static struct win *cap_win;		/* (a game reading the mouse: no pointer -- below) */
#endif

static void ptr_show(void)
{
#ifdef SHADOW	/* (the screen's picture, whatever fb is now -- a band, a
		 * window's: drawn there, the arrow went into it) */
#define PFB	scr_fb
#else
#define PFB	fb
#endif
	int row, b, x = mx - pshape->hx, y = my - pshape->hy;

#if (!defined(MACPLUS) || defined(SE30)) && !defined(AMIGA)
	if (cap_win)		/* (the game's mouse: its card, say, the pointer) */
		return;
#endif
#ifdef SHADOW	/* (nx_present lays it over the screen, where it is now) */
	(void)row, (void)b, (void)x, (void)y;
	ptr_on = 1;
	return;
#else
#ifdef MACPLUS
	if (kc) {
		if (kc_held) {
			kc_held = 0;
			mpc_done(kc);	/* (the kernel puts it back) */
		}
		kc_tick();
		return;
	}
#endif
#ifdef AMIGA
	(void)row, (void)b, (void)x, (void)y;
	if (ap)
		ap->on = !cap_win && !full_c && !ptr_leased();
	ptr_on = 1;
	return;
#endif
#ifdef NATIVE	/* (the color desktop's: the kernel's, always) */
	(void)row, (void)b, (void)x, (void)y;
	return;
#else
#if !defined(MACPLUS) || defined(SE30)
	if (ptr_leased()) {		/* (over a window that draws itself: hidden) */
		ptr_hide_r0(R(0, 0, SW, SH));
		return;
	}
#endif
	/*
	 * Where it is already (to the pixel: kept by the byte, a move of less
	 * than 8 across wasn't seen, and it went in jumps of 8), nothing to do.
	 * Else moved in one pass down the screen, as the Plus's kernel does:
	 * on each row the old one's pixels put back, then the new one's drawn
	 * -- taken off whole and drawn again, it was off the screen between,
	 * and the screen showed it flicker and lag.
	 */
	if (ptr_on && under_px == x && under_y == y)
		return;
	{
		int old = ptr_on, ox = under_x, oy = under_y;
		int top = old && oy < y ? oy : y, bot = (old && oy > y ? oy : y) + 16;
		u8 nu[16][3], nm[16][3];
#if !defined(MACPLUS) || defined(SE30)
		/* (a leased window by it at all: else no window looked for at
		 * each of its 48 bytes -- most of what drawing it cost) */
		int near = lease_in(R(x - 8, top, x + 32, bot));
#endif

		memset(nm, 0, sizeof(nm));
		for (row = top; row < bot; row++) {
			int r;

			if (row < 0 || row >= SH)
				continue;
			r = row - oy;
			if (old && r >= 0 && r < 16)
				for (b = 0; b < 3; b++) {
					int bx = (ox >> 3) + b;

					if (bx >= 0 && bx < SW / 8 && under_m[r][b]) {
						u8 *p = PFB + row * STRIDE + bx;

						*p = (*p & ~under_m[r][b]) | (under[r][b] & under_m[r][b]);
					}
				}
			r = row - y;
			if (r >= 0 && r < 16) {
				unsigned int m = (unsigned int)pshape->mask[r] << 8 >> (x & 7);
				unsigned int v = (unsigned int)pshape->ink[r] << 8 >> (x & 7);

				for (b = 0; b < 3; b++) {
					int bx = (x >> 3) + b;
					u8 *p, bm = m >> (16 - 8 * b), bv = v >> (16 - 8 * b);

					if (bx < 0 || bx >= STRIDE)
						continue;
#if !defined(MACPLUS) || defined(SE30)
					if (near)
						bm &= ~ptr_lease_bits(row, bx);	/* (over a leased window: its app's) */
#endif
					p = PFB + row * STRIDE + bx;
					nu[r][b] = *p;
					nm[r][b] = bm;
					*p = (*p & ~bm) | (bv & bm);
				}
			}
		}
		memcpy(under, nu, sizeof(under));
		memcpy(under_m, nm, sizeof(under_m));
#ifdef SHADOW
		nx_dirty(R(x - 8, top, x + 32, bot));
		if (old)
			nx_dirty(R(ox, oy, ox + 24, oy + 16));
#endif
	}
	under_x = x & ~7;
	under_px = x;
	under_y = y;
	ptr_on = 1;
#endif
#endif
#undef PFB
}

/* the pointer's moved to x, y (by a script, or our own reckoning) */
/* the pointer's shape now (pshapes: 0 the arrow, 1 the hand, 2 the I-beam,
 * 3 left and right) */
static void ptr_shape(int k)
{
	if (pshape == &pshapes[k])
		return;
	ptr_hide_r0(R(0, 0, SW, SH));	/* (off, in its old shape) */
	pshape = &pshapes[k];
#ifdef AMIGA
	if (ap)
		ap_image();
#endif
#ifdef MACPLUS
	if (kc) {
		kc->hotx = pshape->hx;
		kc->hoty = pshape->hy;
		memcpy(kc->mask, pshape->mask, sizeof(kc->mask));
		memcpy(kc->ink, pshape->ink, sizeof(kc->ink));
		mpc_preshift(kc);
	}
#endif
	ptr_show();
}

static void ptr_set(int x, int y)
{
	mx = min(SW - 1, max(0, x));
	my = min(SH - 1, max(0, y));
#ifdef AMIGA
	if (ap && !ap_moved) {
		ap->x = mx;
		ap->y = my;
	}
#endif
#ifdef MACPLUS
	if (kc) {
		kc->x = mx;
		kc->y = my;
	}
#endif
}

/* ---- icons: 32x32, a bitmap and its mask (nxfiles' shapes) ---- */

enum { I_FOLDER, I_DOC, I_TEXT, I_APP, I_FLOPPY, I_BADDISK, I_HD, I_RAM, I_TRASH, I_TRASHFULL,
       I_PKG, I_COUNT };

typedef struct {
	u16 bits[64];
	u16 mask[64];
} Icon;

static Icon *icons;		/* [I_COUNT], allocated */

static void ipx(u16 *b, int x, int y)
{
	if (x >= 0 && x < 32 && y >= 0 && y < 32)
		b[y * 2 + (x >> 4)] |= 0x8000 >> (x & 15);
}

static void ihline(u16 *b, int x1, int x2, int y)
{
	for (; x1 <= x2; x1++)
		ipx(b, x1, y);
}

static void ivline(u16 *b, int x, int y1, int y2)
{
	for (; y1 <= y2; y1++)
		ipx(b, x, y1);
}

static void ibox(u16 *b, int x1, int y1, int x2, int y2)
{
	ihline(b, x1, x2, y1);
	ihline(b, x1, x2, y2);
	ivline(b, x1, y1, y2);
	ivline(b, x2, y1, y2);
}

static void ifill(u16 *b, int x1, int y1, int x2, int y2)
{
	for (; y1 <= y2; y1++)
		ihline(b, x1, x2, y1);
}

static void page(Icon *ic)
{
	int i;

	ibox(ic->bits, 6, 1, 25, 30);
	for (i = 0; i < 6; i++) {
		ic->bits[(1 + i) * 2 + 1] &= ~(0xffff >> (4 + i));
		ipx(ic->bits, 20 + i, 1 + i);
	}
	ivline(ic->bits, 19, 1, 7);
	ihline(ic->bits, 19, 25, 7);
	ivline(ic->bits, 25, 7, 30);
	ifill(ic->mask, 6, 1, 25, 30);
	for (i = 0; i < 6; i++)
		ic->mask[(1 + i) * 2 + 1] &= ~(0xffff >> (5 + i));
}

static void make_icons(void)
{
	Icon *ic;
	int i, x, y;

	ic = &icons[I_FOLDER];
	ibox(ic->bits, 0, 9, 31, 27);
	ihline(ic->bits, 4, 11, 6);
	ihline(ic->bits, 2, 3, 7);
	ihline(ic->bits, 12, 13, 7);
	ihline(ic->bits, 1, 2, 8);
	ihline(ic->bits, 13, 14, 8);
	ifill(ic->mask, 0, 9, 31, 27);
	ifill(ic->mask, 4, 6, 11, 6);
	ifill(ic->mask, 2, 7, 13, 7);
	ifill(ic->mask, 1, 8, 14, 8);

	page(&icons[I_DOC]);
	page(&icons[I_TEXT]);
	for (i = 11; i <= 26; i += 3)
		ihline(icons[I_TEXT].bits, 9, i == 26 ? 16 : 22, i);

	/* a package (.nugpkg, Packages'): a box, taped shut */
	ic = &icons[I_PKG];
	ibox(ic->bits, 2, 11, 23, 30);			/* its front */
	for (i = 0; i <= 7; i++) {
		ipx(ic->bits, 2 + i, 11 - i);		/* the top's left edge */
		ipx(ic->bits, 23 + i, 11 - i);		/* its front's top-right, back */
		ipx(ic->bits, 23 + i, 30 - i);		/* the side's bottom */
	}
	ihline(ic->bits, 9, 30, 4);			/* the top's back */
	ivline(ic->bits, 30, 4, 23);			/* the side's back */
	for (y = 12; y <= 29; y++)			/* the tape down the front */
		ihline(ic->bits, 11, 14, y);
	for (i = 0; i <= 6; i++)			/* and over the top */
		ihline(ic->bits, 12 + i, 15 + i, 10 - i);
	for (y = 5; y <= 22; y += 2)			/* the side shaded */
		for (x = 25; x <= 29; x++)
			if (((x + y) & 1) && y <= 29 - (x - 23) && y >= 11 - (x - 23) + 1)
				ipx(ic->bits, x, y);
	for (y = 4; y <= 30; y++)			/* its mask: all of it */
		for (x = 2; x <= 30; x++)
			if (y >= 11 - (x - 2 < 7 ? x - 2 : 7) && (x <= 23 || y <= 30 - (x - 23)))
				ipx(ic->mask, x, y);

	ic = &icons[I_APP];
	ibox(ic->bits, 2, 4, 29, 27);
	ifill(ic->bits, 2, 4, 29, 9);
	ihline(ic->bits, 6, 18, 14);
	ihline(ic->bits, 6, 24, 17);
	ihline(ic->bits, 6, 14, 20);
	ifill(ic->bits, 6, 23, 8, 24);
	ifill(ic->mask, 2, 4, 29, 27);

	ic = &icons[I_FLOPPY];
	ibox(ic->bits, 2, 2, 29, 29);
	ibox(ic->bits, 9, 2, 23, 12);
	ifill(ic->bits, 18, 4, 20, 10);
	ibox(ic->bits, 6, 16, 25, 29);
	ihline(ic->bits, 9, 22, 20);
	ihline(ic->bits, 9, 19, 23);
	ifill(ic->mask, 2, 2, 29, 29);

	icons[I_BADDISK] = icons[I_FLOPPY];
	ic = &icons[I_BADDISK];
	for (y = 17; y <= 28; y++)
		for (x = 7; x <= 24; x++)
			ic->bits[y * 2 + (x >> 4)] &= ~(0x8000 >> (x & 15));
	ihline(ic->bits, 14, 17, 18);
	ipx(ic->bits, 13, 19); ipx(ic->bits, 18, 19);
	ipx(ic->bits, 18, 20); ipx(ic->bits, 17, 21);
	ipx(ic->bits, 16, 22); ivline(ic->bits, 15, 23, 24);
	ipx(ic->bits, 15, 27);

	ic = &icons[I_HD];
	ibox(ic->bits, 1, 10, 30, 23);
	ihline(ic->bits, 4, 20, 14);
	ifill(ic->bits, 24, 18, 26, 19);
	ihline(ic->bits, 2, 29, 24);
	ifill(ic->mask, 1, 10, 30, 24);

	ic = &icons[I_RAM];
	ifill(ic->bits, 7, 7, 24, 24);
	for (i = 9; i <= 23; i += 3) {
		ihline(ic->bits, 2, 6, i);
		ihline(ic->bits, 25, 29, i);
	}
	ifill(ic->mask, 7, 7, 24, 24);
	for (i = 9; i <= 23; i += 3) {
		ihline(ic->mask, 2, 6, i);
		ihline(ic->mask, 25, 29, i);
	}
	for (y = 10; y <= 21; y++)		/* its label: white, a square */
		for (x = 10; x <= 21; x++)
			ic->bits[y * 2 + (x >> 4)] &= ~(0x8000 >> (x & 15));
	ibox(ic->bits, 12, 12, 19, 19);

	/* the Trash: a can with a lid and a handle, four grooves; full, the
	 * same lid lifted off and tipped, what's in it showing between (the
	 * one becomes the other, the lid no smaller) (desktop/trash.py draws them) */
	{
		static const unsigned int eb[32] = {
			0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x0003c000, 0x00042000,
			0x0ffffff0, 0x08000010, 0x0ffffff0, 0x03ffffc0, 0x02000040, 0x02000040,
			0x02222240, 0x02444440, 0x02444440, 0x02444440, 0x02444440, 0x02444440,
			0x02444440, 0x02444440, 0x02444440, 0x02444440, 0x02444440, 0x02444440,
			0x02444440, 0x02444440, 0x02444440, 0x02222240, 0x02000040, 0x02000040,
			0x01ffff80, 0x00000000 };
		static const unsigned int em[32] = {
			0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x0003c000, 0x0007e000,
			0x0ffffff0, 0x0ffffff0, 0x0ffffff0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x01ffff80, 0x00000000 };
#ifdef FINDER
		static const unsigned int fb[32] = {
			0x00000000, 0x0003c000, 0x0fc42000, 0x083ffff0, 0x0fc00010, 0x003ffff0,
			0x00c14180, 0x0122a240, 0x02141420, 0x03ffffc0, 0x02000040, 0x02000040,
			0x02222240, 0x02444440, 0x02444440, 0x02444440, 0x02444440, 0x02444440,
			0x02444440, 0x02444440, 0x02444440, 0x02444440, 0x02444440, 0x02444440,
			0x02444440, 0x02444440, 0x02444440, 0x02222240, 0x02000040, 0x02000040,
			0x01ffff80, 0x00000000 };
		static const unsigned int fm[32] = {
			0x00000000, 0x0003c000, 0x0fc7e000, 0x0ffffff0, 0x0ffffff0, 0x003ffff0,
			0x00ffff80, 0x01ffffc0, 0x03ffffe0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0, 0x03ffffc0,
			0x01ffff80, 0x00000000 };
#endif
#ifdef FINDER
		static const unsigned int *const tt[2][2] = { { eb, em }, { fb, fm } };
#else
		static const unsigned int *const tt[1][2] = { { eb, em } };	/* (no full one) */
#endif
		int k;

		for (k = 0; k < (int)(sizeof(tt) / sizeof(tt[0])); k++) {
			ic = &icons[k ? I_TRASHFULL : I_TRASH];
			for (y = 0; y < 32; y++) {
				ic->bits[y * 2] = tt[k][0][y] >> 16;
				ic->bits[y * 2 + 1] = tt[k][0][y];
				ic->mask[y * 2] = tt[k][1][y] >> 16;
				ic->mask[y * 2 + 1] = tt[k][1][y];
			}
		}
	}
}

/* an icon (from I_COUNT on, an app's own: wm_icons[icon - I_COUNT]): on
 * white, its mask needn't be drawn unless it's selected */
#ifdef COLOR8
/*
 * In color, Platinum's icons (desktop/icons8.h, mkicons8.py): a byte a
 * pixel in the palette, under a mask; the same numbers as the 1-bit
 * ones (I_, then wmicons.h's WMI_), then a few of their own (icon8_names).
 * Selected, each pixel darkened, as Mac OS 8's; dimmed, halfway to white.
 */
#include "icons8.h"
_Static_assert(ICON8_BUILTIN == I_COUNT && ICON8_PROGRAMS == WMI_COUNT, "icons8.h is stale: desktop/mkicons8.py");
static u8 dark8[256];		/* (a selected icon's: each color darkened -- pal_init) */

static void icon8(int x, int y, int icon, const u8 *map)
{
	const u8 *p = icon8_px[icon];
	const unsigned int *m = icon8_mask[icon];
	int r, c, x0 = max(clip.x0, max(x, 0)), x1 = min(clip.x1, min(x + 32, surf_w));

	for (r = 0; r < 32; r++, p += 32) {
		u8 *d;

		if (y + r < clip.y0 || y + r >= clip.y1 || y + r < 0)
			continue;
		d = fb[(y + r) * stride].p;
		for (c = x0 - x; c < x1 - x; c++)
			if (m[r] & (0x80000000u >> c))
				d[x + c] = map ? map[p[c]] : p[c];
	}
}
#endif

static void draw_icon(int x, int y, int icon, int sel, int on_white)
{
#ifdef COLOR8
	(void)on_white;
	if (icon < ICON8_COUNT) {
		icon8(x, y, icon, sel ? dark8 : NULL);
		return;
	}
#endif
	const u16 *bits = icon < I_COUNT ? icons[icon].bits : wm_icons[icon - I_COUNT];
	const u16 *mask = icon < I_COUNT ? icons[icon].mask : wm_masks[icon - I_COUNT];

	if (sel || !on_white)
		blit(x, y, 32, 32, mask, sel ? P_SET : P_CLR);
	blit(x, y, 32, 32, bits, sel ? P_CLR : P_SET);
}

/* an icon grayed (a disk not ready yet): its outline kept (dotted, it was
 * lost in the desktop's gray), the lines within every other dot */
static void draw_icon_dim(int x, int y, int icon)
{
#ifdef COLOR8
	if (icon < ICON8_COUNT) {
		icon8(x, y, icon, dim8);
		return;
	}
#endif
	const u16 *bits = icon < I_COUNT ? icons[icon].bits : wm_icons[icon - I_COUNT];
	const u16 *mask = icon < I_COUNT ? icons[icon].mask : wm_masks[icon - I_COUNT];
	u16 g[64];
	int r;

	for (r = 0; r < 32; r++) {
		unsigned long m = (unsigned long)mask[r * 2] << 16 | mask[r * 2 + 1];
		unsigned long up = r ? (unsigned long)mask[r * 2 - 2] << 16 | mask[r * 2 - 1] : 0;
		unsigned long dn = r < 31 ? (unsigned long)mask[r * 2 + 2] << 16 | mask[r * 2 + 3] : 0;
		unsigned long b = (unsigned long)bits[r * 2] << 16 | bits[r * 2 + 1];
		unsigned long in = m & up & dn & m << 1 & m >> 1;	/* (the mask's edge not in it) */
		unsigned long v = (b & ~in) | (b & in & (r & 1 ? 0x55555555UL : 0xAAAAAAAAUL));

		g[r * 2] = v >> 16;
		g[r * 2 + 1] = v;
	}
	blit(x, y, 32, 32, mask, P_CLR);
	blit(x, y, 32, 32, g, P_SET);
}

/* a label centered at cx, its top at y: a white box (black, selected) */
static void draw_label(int cx, int y, const char *s, int sel)
{
	int w = str_w(s);

	fill(cx - w / 2 - 2, y, cx - w / 2 + w + 2, y + font_h + 1, sel ? BLACK : WHITE);
	text(cx - w / 2, y, s, sel ? WHITE : BLACK);
}

/* two names the same but for case, spaces and hyphens ("Chuck-a Puck",
 * the icons' "chuck-a-puck": its icon was never found) */
static int name_is(const char *a, const char *b)
{
	for (;; a++, b++) {
		while (*a == ' ' || *a == '-')
			a++;
		while (*b == ' ' || *b == '-')
			b++;
		if ((*a | 0x20) != (*b | 0x20) || !*a || !*b)
			return !*a && !*b;
	}
}

/* the app's icon for a name ("Terminal", "nugmon"), or -1 */
static int app_icon(const char *name)
{
	unsigned i;

#ifdef NEXT	/* ("FrogSurf NeXT", and its window's "FrogSurf NeXT: ...":
		 * FrogSurf's icon) */
	if (!strncmp(name, "FrogSurf NeXT", 13))
		name = "FrogSurf";
#endif
	for (i = 0; i < sizeof(wm_icon_names) / sizeof(wm_icon_names[0]); i++)
		if (name_is(name, wm_icon_names[i].name))
			return I_COUNT + wm_icon_names[i].icon;
#ifdef COLOR8
	for (i = 0; i < sizeof(icon8_names) / sizeof(icon8_names[0]); i++)
		if (name_is(name, icon8_names[i].name))
			return icon8_names[i].icon;
#endif
	return -1;
}

/* ---- windows ---- */

/* a double click's time: the Lisa, slower, may come to the second late */
#ifdef MACPLUS
#define DBL_MS	500
#else
#define DBL_MS	800
#endif

#define MBH		20	/* the menu bar */
#define CYCAPTION	19
#ifdef AMIGA
#define CYTEXTBASE	14	/* (Topaz's 16 rows: in the middle) */
#else
#define CYTEXTBASE	13
#endif
#define TOP		(1 + CYCAPTION + 1)	/* the frame above the content */
#define CYGROW		11	/* the grow strip */
#define CXGROW		16

#ifdef COLOR8
/* the title bars' face (Appearance's): TB_PLAIN the platinum gray, TB_BRUSHED
 * brush8's grain, TB_ALUMINUM and TB_SILVER metal8.h's tiles -- photos',
 * made by desktop/mktexture8.py from those in textures/ (HAVE_METAL8,
 * HAVE_SILVER8 each there only with its photo), TB_COPE Cope-ium (cope8:
 * Copland's playful frame, see-through in places), TB_OSX OS-EX (osx8: Mac
 * OS X 10.2's pinstripes, its three buttons, a shadow). Silver the first,
 * if it's there. */
enum { TB_PLAIN, TB_BRUSHED, TB_ALUMINUM, TB_SILVER, TB_COPE, TB_OSX, TB_N };
#if __has_include("metal8.h")
#include "metal8.h"
#endif
#if defined(HAVE_METAL8) || defined(HAVE_SILVER8)
#define HAVE_TILE8	1
#endif
#ifdef HAVE_SILVER8
static int tb_style = TB_SILVER;
#else
static int tb_style = TB_BRUSHED;
#endif
/* Cope-ium's and OS-EX's frames: wider than the rest -- bands (Cope-ium's)
 * or a shadow (OS-EX's) at the left, right and bottom (FR_L, FR_R, FR_B
 * past the 1-pixel border), the caption's height the same; parts of them
 * see-through, so the windows are drawn as two layers (TB_LAYER:
 * repaint_draw's contents, then frames_over's frames back to front) */
#define COPE		(tb_style == TB_COPE)
#define OSX		(tb_style == TB_OSX)
/* the Dock (dock_draw): with OS-EX, always, or never (Appearance's) */
enum { DOCK_OSX, DOCK_ALWAYS, DOCK_NEVER };
static int dock_pref = DOCK_OSX;
/* (the Dock's Settings: its icons' size, how much they magnify -- 0 none,
 * 10 the most -- a launch bounced, a window minimized shown going there) */
static int dk_size = 32, dk_magk = 4, dk_bounce_on = 1, dk_fx = 1;
#define DK_LISTN	24
static char dk_list[DK_LISTN][32];	/* (its apps after Nugget HD: dock_draw's dk_favs to start) */
static int dk_nlist = -1;		/* (-1: dk_favs, not set yet) */
#define DOCK_SHOWN	(dock_pref == DOCK_ALWAYS || (dock_pref == DOCK_OSX && OSX))
#define DK_H		(dk_size + 10)	/* (its panel's height, unmagnified) */
static struct rect dock_reach(void);
static int dk_mx = -1;
static int dkp = -1;			/* (an item of it pressed: -1 none) */
static char dkb_name[32];		/* (bouncing: its name) */
static int dock_press(void);
static void dock_moved(void);
static void dock_released(void);
static int dock_anim(void);
static void dock_file_moved(void);
static int dock_file_drop(void);		/* (the pointer over the Dock: its x; -1 not) */
/* (a window dragged: the window itself as it goes (1), or its outline,
 * moved when it's let go -- Appearance's) */
static int live_drag = 0;		/* (outline by default: a live drag slow on a NuBus card) */
static int drag_live;			/* (this drag's live) */
static struct rect drag_seen;		/* (all it went over: drawn again when it's let go --
					 * the windows under it asked to draw meanwhile, put
					 * off, quiet()'s; VisualLua's form left in crumbs) */
#define TB_LAYER	(COPE || OSX)
#define FR_L		(COPE ? 7 : OSX ? 3 : 0)
#define FR_R		(COPE ? 7 : OSX ? 3 : 0)
#define FR_B		(COPE ? 4 : OSX ? 5 : 0)
#else
#define COPE		0
#define OSX		0
#define DOCK_SHOWN	0
#define DK_H		0
#define live_drag	0
#define drag_live	0
#define dock_reach()	R(0, 0, 0, 0)
#define TB_LAYER	0
#define FR_L		0
#define FR_R		0
#define FR_B		0
#endif
#ifdef MMUMAC
#define MAXWIN		24	/* (the MMU Macs' memory: more at once) */
#else
#define MAXWIN		10
#endif

enum { WF_GROW = 1, WF_NOMOVE = 2, WF_MODAL = 4, WF_LIVE = 8, WF_PLAIN = 16, WF_KEYS = 32,
       WF_LIVEALL = 64, WF_OWNGROW = 128, WF_ASKCLOSE = 256 };
/* ASKCLOSE: an app's window that its close box (or Option-W) only asks to
 * close (NE_CLOSED, 1): the app closes it, or not (NugEdit's "Save changes?") */
/* LIVEALL: its live tile's all its own (no label); OWNGROW: it can be
 * resized, but draws its size box itself, in its content's bottom right
 * corner (an app's: NUG_OWN_GROW), so there's no grow strip */

struct win;
struct win_ops {
	void (*draw)(struct win *w, struct rect r);	/* content, within r */
	void (*key)(struct win *w, const char *s, int n);
	void (*close)(struct win *w);
	void (*click)(struct win *w, int x, int y, int dbl);	/* in the content */
	void (*tick)(struct win *w);		/* now and then (timers, the pointer) */
	void (*resized)(struct win *w);
	void (*up)(struct win *w, int x, int y);	/* the button let go */
	void (*tile)(struct win *w, int x, int y);	/* a live tile's inside */
	const struct wmenus *menus;		/* menus of its own (NugEdit's strip) */
	const char *app;			/* a built-in app's: its name (the menu bar's) */
	const char *const *mnames;		/* (and the titles of its menus there) */
};

/* a window's menus: its titles (where they are on the screen), each built
 * (add_mitem) when it opens, and what's done with the item chosen */
struct wmenus {
	int (*title_at)(struct win *w, int x, int y);	/* -1: none there */
	void (*build)(struct win *w, int t, int *x, int *y);	/* where it opens */
	void (*title)(struct win *w, int t, int inv);	/* drawn, inverted or not */
	void (*choose)(struct win *w, int t, int item);
};

struct win {
	int x, y, w, h;			/* the content */
	int minw, minh;
	char title[40];
	const struct win_ops *ops;
	void *data;
	int flags;
	int icon;			/* its tile's (I_ or an app's) */
	int tile;			/* minimized: its place + 1, else 0 */
	int zoomed, zx, zy, zw, zh;	/* maximized: where it was before */
	int side;			/* (let go at the screen's side: 1 its left half,
					 * 2 its right -- tile_half's; 0 not) */
};

static struct win *wins[MAXWIN];	/* from the back; the last is in front */
static int nwins;

static struct rect w_content(struct win *w) { return R(w->x, w->y, w->x + w->w, w->y + w->h); }

static int grow_h(struct win *w) { return (w->flags & WF_GROW) ? CYGROW + 1 : 0; }

/* all of it: the border, the caption, the grow strip */
static struct rect w_outer(struct win *w)
{
	if (w->flags & WF_PLAIN)		/* (no frame: the Wait box) */
		return R(w->x, w->y, w->x + w->w, w->y + w->h);
	return R(w->x - 1 - FR_L, w->y - TOP, w->x + w->w + 1 + FR_R, w->y + w->h + grow_h(w) + 1 + FR_B);
}

static struct win *front(void)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (!wins[i]->tile)
			return wins[i];
	return NULL;
}

static struct win *modal(void)
{
	struct win *f = front();

	return f && (f->flags & WF_MODAL) ? f : NULL;
}

/* the bars beside a front window's title, as on the Lisa */
#define LISA_BARS_W	24

static void lisa_bars(int edge, int dir, int y)
{
	static const u8 width[] = { 4, 3, 2, 1, 1, 1 };
	int i, d = 1;

	for (i = 0; i < (int)sizeof(width); i++) {
		int x = dir > 0 ? edge + d : edge - d - width[i] + 1;

		fill(x, y, x + width[i], y + CYCAPTION, BLACK);
		d += width[i] + 1;
	}
}

#ifdef COLOR8
/*
 * The color desktop's frame: beveled gray. The caption a raised face, its
 * front window's title on a dark plate, the 1-bit frame's bars engraved
 * beside it; a window behind flat and paler, its title
 * gray, no close box. All in the 1-bit frame's places: the same sizes.
 */
static struct win *closing;		/* (its close box held: the clicks') */


/*
 * Brushed metal (the caption's face, round its bars and title): rows of
 * streaks in the grays about the face -- each row its own streaks' length
 * and offset, each streak its shade, all by a hash of where it is in the
 * window (ox, oy its corner): the same at each redraw, and moved with the
 * window, never swimming. In front, darker (0xBB-0xEE about 0xCC and
 * 0xDD); behind, paler (0xDD-0xFF).
 */
static u32 brush_h(u32 v)
{
	v ^= v >> 16;
	v *= 0x7FEB352Du;
	v ^= v >> 15;
	v *= 0x846CA68Bu;
	return v ^ v >> 16;
}

static void brush8(int x0, int y0, int x1, int y1, int ox, int oy, int active)
{
	/* (the grays in steps: 0xBB 0xCC 0xDD 0xEE 0xFF -- 192 is 0xCC) */
	static const u8 gray[5] = { C_MID, 192, C_FACE, C_LITE, 255 };
	struct rect r = r_and(R(x0, y0, x1, y1), clip);
	int y, x;

	if (r.x1 > surf_w)
		r.x1 = surf_w;
	for (y = r.y0; y < r.y1; y++) {
		/* each row a line of its own shade (in front 0xCC or 0xDD, mostly
		 * 0xDD; behind a step paler), now and then a long streak a step
		 * lighter or darker along it: thin lines, as brushed metal */
		u32 row = brush_h((u32)(y - oy) * 0x9E3779B9u + 0x1234567u);
		int base = (active ? 1 : 2) + ((row & 3) != 0), len = 24 + row % 41, off = (row >> 8) % len;
		u8 *d = fb[y * stride].p;

		for (x = r.x0; x < r.x1; x++) {
			int k = (x - ox + off) / len, g = base;
			u32 v = brush_h(row ^ (u32)k * 0x85EBCA6Bu);

			if ((v & 7) == 0)
				g--;
			else if ((v & 7) == 1)
				g++;
			d[x] = gray[g < 0 ? 0 : g > 4 ? 4 : g];
		}
	}
}

#ifdef HAVE_TILE8
/* a photo's tile (metal8.h's) along a caption (ox, oy its corner: moved
 * with the window); behind, a step paler */
static void metal8_fill(const u8 (*tile)[METAL8_W], int x0, int y0, int x1, int ox, int oy, int active)
{
	static const u8 up[9][2] = { { 19, 236 }, { 236, 149 }, { 149, 7 }, { 7, 237 }, { 237, 192 },
				     { 192, 238 }, { 238, 239 }, { 239, 255 }, { 255, 255 } };
	struct rect r = r_and(R(x0, y0, x1, y0 + CYCAPTION), clip);
	int y, x, i;

	if (r.x1 > surf_w)
		r.x1 = surf_w;
	for (y = r.y0; y < r.y1; y++) {
		const u8 *t = tile[(y - oy) % METAL8_ROWS];
		u8 *d = fb[y * stride].p;

		for (x = r.x0; x < r.x1; x++) {
			u8 v = t[(x - ox) % METAL8_W];

			if (!active)
				for (i = 0; i < 9; i++)
					if (up[i][0] == v) {
						v = up[i][1];
						break;
					}
			d[x] = v;
		}
	}
}
#endif

/* the close box, 11 by 11 at bx, by: a raised square (held: pressed in) */
static void close_box8(int bx, int by, int held)
{
	rect_c(bx, by, 11, 11, C_DARK);
	fill_c(bx + 1, by + 1, bx + 10, by + 10, held ? C_MID : C_FACE);
	bevel(bx + 1, by + 1, bx + 10, by + 10, held);
}

/* the 1-bit frame's bars beside the title (lisa_bars: 4, 3, 2, 1, 1, 1 wide,
 * a gap between), the caption's full height as there, through its bevel:
 * each dark, lit at its right; the title on a charcoal plate between,
 * pressed in */
static void bars8(int edge, int dir, int y, pix ink)
{
	static const u8 width[] = { 4, 3, 2, 1, 1, 1 };
	int i, d = 1, y1 = y + CYCAPTION;

	for (i = 0; i < (int)sizeof(width); i++) {
		int x = dir > 0 ? edge + d : edge - d - width[i] + 1;

		fill_c(x, y, x + width[i], y1, ink);
		fill_c(x + width[i], y, x + width[i] + 1, y1, C_WHITE);
		d += width[i] + 1;
	}
}

/* (behind, both grayed: ink 0xAA, the plate 0xBB) */
static void plate8(int x0, int x1, int y, int active)
{
	int y0 = y + 2, y1 = y + CYCAPTION - 2;
	pix e = C_DARK;

	if (!active) {		/* (behind: the plate flat, no bevel round it) */
		fill_c(x0, y0, x1 + 1, y1 + 1, C_MID);
		return;
	}
	fill_c(x0, y0, x1, y1, 18);	/* (0x44) */
	fill_c(x0, y0, x1, y0 + 1, e);
	fill_c(x0, y0, x0 + 1, y1, e);
	fill_c(x0, y1, x1 + 1, y1 + 1, C_WHITE);
	fill_c(x1, y0, x1 + 1, y1, C_WHITE);
}

static void cope8(struct win *w);
static void osx8(struct win *w);

static void draw_frame8(struct win *w)
{
	struct rect o = w_outer(w);
	int x = w->x, y = o.y0 + 1, cw = w->w, active = w == front(), has = w->title[0] != 0;
	int bx = o.x0 + 8, by = y + 4, left = x + 21, right = x + cw - 4, tw = 0, tx = 0;
	int box = 0, bars = 0;

	if (r_empty(r_and(clip, o)))	/* (none of it in the clip: each piece of a
					 * frame drawn alone, frames_over's) */
		return;
	if (COPE) {
		cope8(w);
		return;
	}
	if (OSX) {
		osx8(w);
		return;
	}

	rect_c(o.x0, o.y0, o.x1 - o.x0, o.y1 - o.y0, active ? C_BLACK : C_SHAD);
	if (tb_style == TB_BRUSHED)
		brush8(x, y, x + cw, y + CYCAPTION, x, y, active);
#ifdef HAVE_METAL8
	else if (tb_style == TB_ALUMINUM)
		metal8_fill(metal8, x, y, x + cw, x, y, active);
#endif
#ifdef HAVE_SILVER8
	else if (tb_style == TB_SILVER)
		metal8_fill(silver8, x, y, x + cw, x, y, active);
#endif
	else
		fill_c(x, y, x + cw, y + CYCAPTION, active ? C_FACE : C_LITE);
	/* (laid out as the 1-bit frame's: the title in a box 12 wider, the
	 * bars beside it if there's room) */
	if (has) {
		tw = str_w(w->title);
		box = tw + 12;
		bars = LISA_BARS_W;
		if (right - left < box + 2 * bars)
			bars = 0;
		tx = x + (cw - box) / 2;
		if (tx - bars < left)
			tx = left + bars;
		if (tx + box + bars > right)
			tx = max(left + bars, right - bars - box);
	}
	if (active)
		bevel(x, y, x + cw, y + CYCAPTION, 0);
	if (has) {		/* (behind: the same, grayed) */
		plate8(tx, tx + box, y, active);
		if (bars) {
			bars8(tx - 1, -1, y, active ? C_DARK : C_DIM);
			bars8(tx + box, 1, y, active ? C_DARK : C_DIM);
			if (!active)	/* (the left bar's white edge, next to the flat
					 * plate: the plate's, as at its right) */
				fill_c(tx - 1, y + 2, tx, y + CYCAPTION - 1, C_MID);
		}
	}
	if (active)
		close_box8(bx, by, closing == w);
	if (has)
		text_ink(tx + 6, y + CYTEXTBASE - font_asc, w->title, active ? C_WHITE : C_LITE);
	fill_c(x, y + CYCAPTION, x + cw, y + CYCAPTION + 1, active ? C_DARK : C_SHAD);
	if (w->flags & WF_GROW) {
		/* the grow strip: a raised face, the grow box's ridges at its right */
		int sy = w->y + w->h + 1, gx = x + cw - CXGROW, d, i;

		fill_c(x, sy - 1, x + cw, sy, active ? C_DARK : C_SHAD);
		fill_c(x, sy, x + cw, sy + CYGROW, active ? C_FACE : C_LITE);
		if (active) {
			int rx = x + cw - 3, ry = sy + CYGROW - 3;

			bevel(x, sy, x + cw, sy + CYGROW, 0);
			fill_c(gx, sy + 1, gx + 1, sy + CYGROW - 1, C_SHAD);
			fill_c(gx + 1, sy + 1, gx + 2, sy + CYGROW - 1, C_WHITE);
			for (d = 2; d <= 8; d += 3)
				for (i = 0; i <= d; i++) {
					fill_c(rx - d + i, ry - i, rx - d + i + 1, ry - i + 1, C_SHAD);
					fill_c(rx - d + i - 1, ry - i, rx - d + i, ry - i + 1, C_WHITE);
				}
		}
	}
}

/*
 * Cope-ium (TB_COPE): Copland's playful frame, as its Spaz look -- the
 * caption a candy-striped tube, red and blue, green past the title, a blue
 * cap at its right, the title yellow on a black tab, the close box a green
 * knob at its left and a yellow squiggle from it down the left side; an
 * orange band at the right, a purple one at the bottom, the grow box blue.
 * See-through round the tube and at the corners; the bands tinted over
 * what's behind (drawn as a second layer: frames_over). Behind, paler and
 * gray.
 */
static u8 cope_tint[4][256];		/* purple, orange: in front; behind */
static u8 osx_shade[4][256];		/* (OS-EX's shadow: darkest first) */
static u8 cope_c[16];
enum { CP_RED, CP_REDL, CP_REDD, CP_BLUE, CP_BLUEL, CP_BLUED, CP_GRN, CP_GRNL, CP_GRND,
       CP_YEL, CP_YELD, CP_PINK, CP_PURD, CP_ORAD, CP_YELP };

static void cope_init(void)
{
	static const u8 rgb[15][3] = {
		{ 0xFF, 0x33, 0x33 }, { 0xFF, 0x99, 0x99 }, { 0x99, 0x00, 0x00 },
		{ 0x33, 0x33, 0xFF }, { 0x99, 0x99, 0xFF }, { 0x00, 0x00, 0x99 },
		{ 0x33, 0xCC, 0x33 }, { 0x99, 0xFF, 0x99 }, { 0x00, 0x66, 0x00 },
		{ 0xFF, 0xCC, 0x00 }, { 0x99, 0x66, 0x00 }, { 0xFF, 0x99, 0xCC },
		{ 0x33, 0x00, 0x66 }, { 0x66, 0x33, 0x00 }, { 0xFF, 0xFF, 0x99 } };
	static const int tint[4][4] = {	/* r, g, b, how much of it (%) */
		{ 0x99, 0x66, 0xFF, 60 }, { 0xFF, 0x66, 0x00, 65 },
		{ 0xCC, 0xBB, 0xEE, 45 }, { 0xEE, 0xBB, 0x99, 45 } };
	static int done;
	int i, k;

	if (done)
		return;
	done = 1;
	for (i = 0; i < 15; i++)
		cope_c[i] = pal8_near(rgb[i][0], rgb[i][1], rgb[i][2]);
	for (k = 0; k < 4; k++)
		for (i = 0; i < 256; i++) {
			static const int dk[4] = { 34, 22, 13, 6 };
			int pr, pg, pb, a = tint[k][3];

			pal8(i, &pr, &pg, &pb);
			osx_shade[k][i] = pal8_near(pr * (100 - dk[k]) / 100, pg * (100 - dk[k]) / 100,
						    pb * (100 - dk[k]) / 100);

			pal8(i, &pr, &pg, &pb);
			cope_tint[k][i] = pal8_near((pr * (100 - a) + tint[k][0] * a) / 100,
						    (pg * (100 - a) + tint[k][1] * a) / 100,
						    (pb * (100 - a) + tint[k][2] * a) / 100);
		}
}

/* a pixel (in the clip) */
static void cpx(int x, int y, u8 c)
{
	if (x >= clip.x0 && x < clip.x1 && y >= clip.y0 && y < clip.y1 && x < surf_w)
		fb[y * stride].p[x] = c;
}

/* x0, y0 to x1, y1 tinted (what's there seen through) */
static void ctint(int x0, int y0, int x1, int y1, const u8 *t)
{
	struct rect r = r_and(R(x0, y0, x1, y1), clip);
	int y, x;

	if (r.x1 > surf_w)
		r.x1 = surf_w;
	for (y = r.y0; y < r.y1; y++) {
		u8 *d = fb[y * stride].p;

		for (x = r.x0; x < r.x1; x++)
			d[x] = t[d[x]];
	}
}

/* a ball at cx, cy, radius rd: lit from the top left */
static void cope_ball(int cx, int cy, int rd, u8 lit, u8 mid, u8 dark)
{
	int dx, dy;

	if (cx + rd < clip.x0 || cx - rd >= clip.x1 || cy + rd < clip.y0 || cy - rd >= clip.y1)
		return;
	for (dy = -rd; dy <= rd; dy++)
		for (dx = -rd; dx <= rd; dx++) {
			int d2 = dx * dx + dy * dy, l = (dx + 2) * (dx + 2) + (dy + 2) * (dy + 2);

			if (d2 > rd * rd + rd)
				continue;
			cpx(cx + dx, cy + dy, d2 > rd * rd - rd ? C_BLACK :
			    l <= 2 ? C_WHITE : l <= rd * rd / 3 ? lit : dx + dy >= rd ? dark : mid);
		}
}

static void cope8(struct win *w)
{
	static const u8 cap[11] = { 4, 2, 1, 0, 0, 0, 0, 0, 1, 2, 4 };	/* (the tube's ends, round) */
	struct rect o = w_outer(w);
	int x = w->x, cw = w->w, yc = o.y0 + 1, active = w == front(), has = w->title[0] != 0;
	int by = w->y - 1, bot = w->y + w->h, xl = o.x0 + 4, xr = o.x1 - 2, ty = yc + 4;
	int tx = 0, box = 0, split, k, yy, xx;
	const u8 *pur = cope_tint[active ? 0 : 2], *ora = cope_tint[active ? 1 : 3];

	cope_init();
	/* the bands: left and bottom purple, right orange, their outer edges
	 * dark, a dark line round the content */
	ctint(o.x0 + 1, yc + 12, x - 1, o.y1 - 1, pur);
	ctint(x - 1, bot + 1, x + cw + 1, o.y1 - 1, pur);
	ctint(x + cw + 1, yc + 12, o.x1 - 1, o.y1 - 1, ora);
	fill_c(o.x0, yc + 14, o.x0 + 1, o.y1 - 2, active ? cope_c[CP_PURD] : C_SHAD);
	fill_c(o.x0 + 2, o.y1 - 1, o.x1 - 2, o.y1, active ? cope_c[CP_PURD] : C_SHAD);
	fill_c(o.x1 - 1, yc + 14, o.x1, o.y1 - 2, active ? cope_c[CP_ORAD] : C_SHAD);
	cpx(o.x0 + 1, o.y1 - 2, active ? cope_c[CP_PURD] : C_SHAD);
	cpx(o.x1 - 2, o.y1 - 2, active ? cope_c[CP_ORAD] : C_SHAD);
	rect_c(x - 1, by, cw + 2, bot - by + 1, active ? C_BLACK : C_SHAD);
	if (w->flags & WF_GROW)
		fill_c(x - 1, bot + CYGROW + 1, x + cw + 1, bot + CYGROW + 2, active ? C_BLACK : C_SHAD);
	/* the squiggle, down from the knob */
	for (yy = max(yc + 14, clip.y0); yy < min(o.y1 - 3, clip.y1); yy++) {
		static const signed char wave[14] = { 0, 1, 2, 2, 3, 3, 2, 1, 0, -1, -1, -2, -2, -1 };
		int sx = o.x0 + 4 + wave[(yy - yc) % 14];

		cpx(sx, yy, active ? cope_c[CP_YEL] : cope_c[CP_YELP]);
		cpx(sx + 1, yy, active ? cope_c[CP_YEL] : cope_c[CP_YELP]);
		cpx(sx + 2, yy, active ? cope_c[CP_YELD] : C_SHAD);
	}
	/* the corners: bottom left pink, bottom right blue (the grow box) */
	if (active) {
		fill_c(o.x0 + 1, o.y1 - 5, o.x0 + 7, o.y1 - 1, cope_c[CP_PINK]);
		cpx(o.x0 + 1, o.y1 - 5, cope_c[CP_PURD]);
	}
	if (w->flags & WF_GROW) {
		int gx0 = o.x1 - 1 - CXGROW, gy0 = o.y1 - 1 - CYGROW;

		rect_c(gx0, gy0, CXGROW, CYGROW, C_BLACK);
		fill_c(gx0 + 1, gy0 + 1, o.x1 - 2, o.y1 - 2, active ? cope_c[CP_BLUE] : C_MID);
		fill_c(gx0 + 1, gy0 + 1, o.x1 - 2, gy0 + 2, active ? cope_c[CP_BLUEL] : C_LITE);
		for (k = 0; k < CYGROW - 4; k++)
			cpx(o.x1 - 4 - k, gy0 + 2 + k, C_WHITE);
	}
	/* the tube: its stripes to the title, green past it, a blue cap */
	if (has) {
		int left = x + 14, right = x + cw - 14;

		box = str_w(w->title) + 14;
		tx = x + (cw - box) / 2;
		if (tx + box > right)
			tx = right - box;
		if (tx < left)
			tx = left;
	}
	split = has ? tx + box / 2 : x + cw / 2;
	for (k = 0; k < 11; k++) {
		int x0 = xl + cap[k], x1 = xr - cap[k];

		yy = ty + k;
		if (yy < clip.y0 || yy >= clip.y1)
			continue;
		for (xx = max(x0, clip.x0); xx < min(x1, clip.x1); xx++) {
			int edge = k == 0 || k == 10 || xx == x0 || xx == x1 - 1;
			int sh = k <= 2 ? 0 : k <= 6 ? 1 : 2;	/* (lit, mid, dark: a tube) */
			u8 c;

			if (edge)
				c = active ? C_BLACK : C_SHAD;
			else if (xx >= xr - 12) {
				c = active ? cope_c[sh == 0 ? CP_BLUEL : sh == 1 ? CP_BLUE : CP_BLUED] :
					     (sh == 0 ? C_WHITE : sh == 1 ? C_LITE : C_FACE);
				if (xx == xr - 12)
					c = active ? C_BLACK : C_SHAD;
			} else if (xx >= split)
				c = active ? cope_c[sh == 0 ? CP_GRNL : sh == 1 ? CP_GRN : CP_GRND] :
					     (sh == 0 ? C_WHITE : sh == 1 ? C_LITE : C_FACE);
			else {
				int red = (((xx - o.x0) + k) / 5) & 1;

				if (active)
					c = cope_c[(red ? CP_RED : CP_BLUE) + (sh == 0 ? 1 : sh == 1 ? 0 : 2)];
				else
					c = red ? (sh == 2 ? C_MID : C_LITE) : (sh == 0 ? C_WHITE : sh == 1 ? C_FACE : 192);
			}
			cpx(xx, yy, c);
		}
	}
	/* the title's tab: black, round, its whole height */
	if (has) {
		for (k = 0; k < CYCAPTION - 2; k++) {
			int in = k == 0 || k == CYCAPTION - 3 ? 2 : k == 1 || k == CYCAPTION - 4 ? 1 : 0;

			fill_c(tx + in, yc + 1 + k, tx + box - in, yc + 2 + k, active ? C_BLACK : C_SHAD);
		}
		text_ink(tx + 7, yc + CYTEXTBASE - font_asc, w->title, active ? cope_c[CP_YEL] : C_LITE);
	}
	/* the knob: green (held: darker), on a yellow stem */
	fill_c(o.x0 + 4, yc + 12, o.x0 + 6, yc + 15, active ? cope_c[CP_YEL] : cope_c[CP_YELP]);
	if (active)
		cope_ball(o.x0 + 9, yc + 9, 7, closing == w ? cope_c[CP_GRN] : cope_c[CP_GRNL],
			  closing == w ? cope_c[CP_GRND] : cope_c[CP_GRN], cope_c[CP_GRND]);
	else
		cope_ball(o.x0 + 9, yc + 9, 7, C_WHITE, C_LITE, C_MID);
}
/*
 * OS-EX (TB_OSX): Mac OS X 10.2's window -- the caption pinstriped, white
 * and pale gray, round at its top corners, the title black in the middle;
 * its three buttons at the left, glossy: red closes, yellow minimizes,
 * green zooms (gray, a window that can't be sized); a thin gray frame and a
 * soft shadow round it, darker below (over what's behind: the second
 * layer). Behind: paler stripes, the buttons gray, the title gray.
 */
static struct rect osx_btn(struct win *w, int i)
{
	struct rect o = w_outer(w);
	int cx = w->x + 9 + i * 18, cy = o.y0 + 10;

	return R(cx - 7, cy - 7, cx + 8, cy + 8);
}

/* an Aqua button at cx, cy: its rim dark, a highlight at its top, the
 * color glowing at its bottom */
static void osx_ball(int cx, int cy, u8 dark, u8 mid, u8 lit)
{
	int dx, dy, rd = 6;

	if (cx + rd < clip.x0 || cx - rd >= clip.x1 || cy + rd < clip.y0 || cy - rd >= clip.y1)
		return;
	for (dy = -rd; dy <= rd; dy++)
		for (dx = -rd; dx <= rd; dx++) {
			int d2 = dx * dx + dy * dy, ax = dx < 0 ? -dx : dx;
			u8 c;

			if (d2 > rd * rd + rd)
				continue;
			if (d2 > rd * rd - rd)
				c = dark;
			else if (dy <= -2 && ax <= 3 && dy >= -4)
				c = dy == -4 && ax <= 1 ? C_WHITE : lit;
			else if (dy >= 3)
				c = lit;
			else
				c = mid;
			cpx(cx + dx, cy + dy, c);
		}
}

static void osx8(struct win *w)
{
	static const u8 round[3] = { 3, 1, 1 };		/* (the caption's top corners) */
	struct rect o = w_outer(w);
	int x0 = w->x - 1, x1 = w->x + w->w + 1, y0 = o.y0, cy1 = w->y - 1;
	int y1 = w->y + w->h + grow_h(w) + 1, active = w == front(), k, yy, xx, i;
	u8 edge = active ? C_SHAD : C_DIM;

	cope_init();
	/* the shadow: round the frame, below it the most */
	for (yy = max(clip.y0, y0 + 2); yy < min(clip.y1, o.y1); yy++) {
		int dy = yy >= y1 ? yy - y1 + 1 : 0, top = yy < y0 + 6;
		static const signed char sy[6] = { 0, 0, 0, 1, 2, 3 }, sx[4] = { 0, 0, 1, 3 };

		for (xx = max(clip.x0, o.x0); xx < min(min(clip.x1, o.x1), surf_w); xx++) {
			int dx = xx < x0 ? x0 - xx : xx >= x1 ? xx - x1 + 1 : 0, lv;

			if (!dx && !dy)
				continue;
			lv = dx && dy ? sx[dx] + sy[dy] + 1 : dx ? sx[dx] + 1 : sy[dy];
			lv += top;
			if (lv <= 3)
				fb[yy * stride].p[xx] = osx_shade[lv][fb[yy * stride].p[xx]];
		}
	}
	/* the caption: its stripes, round at the top; the line under it */
	for (yy = y0; yy < cy1; yy++) {
		int in = yy - y0 < 3 ? round[yy - y0] : 0;
		u8 c = yy == y0 ? edge : active ? (((yy - y0) & 1) ? C_WHITE : C_LITE) :
		       (((yy - y0) & 3) == 1 ? C_LITE : C_WHITE);

		fill_c(x0 + in, yy, x1 - in, yy + 1, c);
		if (yy > y0) {
			cpx(x0 + in, yy, edge);
			cpx(x1 - 1 - in, yy, edge);
		}
	}
	cpx(x0 + 2, y0 + 1, edge);
	cpx(x1 - 3, y0 + 1, edge);
	fill_c(x0, cy1, x1, cy1 + 1, active ? C_DIM : C_LITE);
	/* the sides and bottom: the frame's thin gray */
	fill_c(x0, cy1, x0 + 1, y1, edge);
	fill_c(x1 - 1, cy1, x1, y1, edge);
	fill_c(x0, y1 - 1, x1, y1, edge);
	if (w->title[0]) {
		int tw = str_w(w->title), tx = w->x + (w->w - tw) / 2;

		int lim = x1 - 6, room = lim - (w->x + 60);

		if (tx < w->x + 60)
			tx = w->x + 60;
		if (tx + tw > lim && room >= 40) {	/* (too long: cut at the frame) */
			struct rect oc = clip;

			clip = r_and(clip, R(tx, y0, lim, cy1));
			text_ink(tx, y0 + 1 + CYTEXTBASE - font_asc, w->title, active ? C_BLACK : C_SHAD);
			clip = oc;
		} else if (tx + tw <= lim)	/* (a narrow window, Eyes: no room, none) */
			text_ink(tx, y0 + 1 + CYTEXTBASE - font_asc, w->title, active ? C_BLACK : C_SHAD);
	}
	/* the buttons */
	for (i = 0; i < 3; i++) {
		static const u8 hue[3][3] = { { CP_REDD, CP_RED, CP_REDL }, { CP_YELD, CP_YEL, CP_YELP },
					      { CP_GRND, CP_GRN, CP_GRNL } };
		struct rect b = osx_btn(w, i);
		int cx = b.x0 + 7, cy = b.y0 + 7, on = active && (i < 2 || (w->flags & (WF_GROW | WF_OWNGROW)));

		if (!on)
			osx_ball(cx, cy, C_DIM, C_LITE, C_WHITE);
		else if (i == 0 && closing == w)
			osx_ball(cx, cy, C_BLACK, cope_c[CP_REDD], cope_c[CP_RED]);
		else
			osx_ball(cx, cy, cope_c[hue[i][0]], cope_c[hue[i][1]], cope_c[hue[i][2]]);
	}
	/* the grow strip: pale, the box's ridges at its right */
	if (w->flags & WF_GROW) {
		int sy = w->y + w->h + 1, rx = x1 - 3, ry = sy + CYGROW - 2;

		fill_c(x0 + 1, sy - 1, x1 - 1, sy, active ? C_DIM : C_LITE);
		for (yy = sy; yy < sy + CYGROW; yy++)
			fill_c(x0 + 1, yy, x1 - 1, yy + 1, ((yy - sy) & 1) ? C_WHITE : C_LITE);
		for (k = 2; k <= 8; k += 3)
			for (i = 0; i <= k; i++)
				cpx(rx - k + i, ry - i, C_SHAD);
	}
}

/*
 * OS-EX's push buttons: Aqua's -- a pill, its ends round, glossy: white
 * at its top, gray in its middle, brighter again at its bottom; the
 * default, a choice that's on, or one held, blue (its words black still)
 */
static int aqua_button(int x, int y, int w, int h, const char *t, int def, int down, int en)
{
	static u8 rowc[2][2][32];	/* (white, blue; its rows by height, up to 32: made once) */
	static int made;
	int blue = en && (def || down), r = h / 2, yy, k;
	u8 rim;

	if (!OSX || h > 32 || h < 8)
		return 0;
	if (!made) {
		made = 1;
		for (k = 0; k < 32; k++) {
			int f = k * 256 / 31, top = k < 16, g = top ? f * 2 : (f - 128) * 2;

			if (top) {	/* (the gloss, to the middle) */
				rowc[0][0][k] = pal8_near(0xFF - 0x11 * g / 256, 0xFF - 0x11 * g / 256, 0xFF - 0x11 * g / 256);
			} else {	/* (darker at the middle, glowing below) */
				rowc[0][0][k] = pal8_near(0xCC + 0x33 * g / 256, 0xCC + 0x33 * g / 256, 0xCC + 0x33 * g / 256);
			}
			/* (the blue in the palette's own steps, banded: no dither's stripes) */
			rowc[1][0][k] = k < 7 ? pal8_near(0x99, 0xCC, 0xFF) : k < 16 ? pal8_near(0x66, 0x99, 0xFF) :
					k < 22 ? pal8_near(0x33, 0x66, 0xFF) : k < 27 ? pal8_near(0x66, 0x99, 0xFF) :
					pal8_near(0x99, 0xCC, 0xFF);
		}
		rowc[0][1][0] = pal8_near(0x66, 0x66, 0x66);
		rowc[1][1][0] = pal8_near(0x00, 0x33, 0x99);
	}
	rim = !en ? C_MID : rowc[blue][1][0];
	for (yy = 0; yy < h; yy++) {
		int d = 2 * yy + 1 - h, in = r - (int)isqrt((unsigned)max(0, (h * h - d * d) / 4));
		u8 c = rowc[blue][0][yy * 31 / (h - 1)];

		if (in > w / 2)
			continue;
		if (yy == 0 || yy == h - 1)
			c = rim;
		fill_c(x + in, y + yy, x + w - in, y + yy + 1, c);
		cpx(x + in, y + yy, rim);
		cpx(x + w - in - 1, y + yy, rim);
		if (yy > 0 && yy < h / 2 && in > 0) {	/* (the round ends: their rim unbroken) */
			int pin = r - (int)isqrt((unsigned)max(0, (h * h - (d - 2) * (d - 2)) / 4));

			if (pin > in + 1) {
				fill_c(x + in, y + yy, x + pin, y + yy + 1, rim);
				fill_c(x + w - pin, y + yy, x + w - in, y + yy + 1, rim);
			}
		} else if (yy >= h / 2 && yy < h - 1) {
			int nin = r - (int)isqrt((unsigned)max(0, (h * h - (d + 2) * (d + 2)) / 4));

			if (nin > in + 1) {
				fill_c(x + in, y + yy, x + nin, y + yy + 1, rim);
				fill_c(x + w - nin, y + yy, x + w - in, y + yy + 1, rim);
			}
		}
	}
	text_ink(x + (w - str_w(t)) / 2, y + (h - font_h) / 2, t, !en ? C_MID : C_BLACK);
	return 1;
}

#endif

/* the frame: as nanowm's (nxpaintnc.c, SCHEME_MAC) */
static void draw_frame(struct win *w)
{
#ifdef COLOR8
	draw_frame8(w);
	return;
#endif
	{
	struct rect o = w_outer(w);
	int x = w->x, y = o.y0 + 1, cw = w->w, active = w == front();
	int left = x + 13 + 8, right = x + cw - 4;
	int tw = 0, tx = 0, box = 0, bars = 0, solid = 0, has = w->title[0] != 0;
	int n = 11, bx = o.x0 + 8, by = y + (CYCAPTION - n) / 2;

	rect(o.x0, o.y0, o.x1 - o.x0, o.y1 - o.y0, BLACK);
	if (has) {
		tw = str_w(w->title);
		box = tw + 12;
		bars = LISA_BARS_W;
		if (right - left < box + 2 * bars)
			bars = 0, solid = active;
		tx = x + (cw - box) / 2;
		if (tx - bars < left)
			tx = left + bars;
		if (tx + box + bars > right)
			tx = max(left + bars, right - bars - box);
	}
	if (active && has && !solid) {
		fill(x, y, x + cw, y + CYCAPTION, WHITE);
		fill(tx, y, tx + box, y + CYCAPTION, BLACK);
		if (bars) {
			lisa_bars(tx - 1, -1, y);
			lisa_bars(tx + box, 1, y);
		}
	} else
		fill(x, y, x + cw, y + CYCAPTION, solid ? BLACK : WHITE);
	/* the close box: a plain square; on black, an opening */
	if (solid)
		fill(bx + 1, by + 1, bx + n - 1, by + n - 1, WHITE);
	else
		rect(bx, by, n, n, BLACK);
	if (has)
		text(tx + 6, y + CYTEXTBASE - font_asc, w->title, active ? WHITE : BLACK);
	fill(x, y + CYCAPTION, x + cw, y + CYCAPTION + 1, BLACK);
	if (w->flags & WF_GROW) {
		/* the grow strip: a line, white, the grow box at the right */
		int sy = w->y + w->h + 1, gx = x + cw - CXGROW;

		fill(x, sy - 1, x + cw, sy, BLACK);
		fill(x, sy, x + cw, sy + CYGROW, WHITE);
		fill(gx, sy, gx + 1, sy + CYGROW, BLACK);
		rect(gx + 6, sy + 3, 7, 6, BLACK);
		rect(gx + 4, sy + 1, 5, 5, BLACK);
	}
	}
}

/* ---- tiles: minimized windows, at the bottom left ---- */

#define TILE		52
#define TILE_GAP	4
#define TROW		9		/* tiles in a row */
#define NROWS		8		/* rows, from the bottom up: at most (tile_maxrows) */
#define NSLOTS		(TROW * NROWS)	/* (a tile's place: its row * TROW + its column) */

static int tile_held;			/* the tile held down: its place + 1 */
static int tile_drag, tile_px, tile_py, tile_lx, tile_ly;	/* dragged: where from; its outline */

static struct rect tile_rect(int slot)
{
	int x = TILE_GAP + (slot % TROW) * (TILE + TILE_GAP), y = SH - (TILE + TILE_GAP) * (1 + slot / TROW);

	if (DOCK_SHOWN)		/* (none: the Dock's, minimized) */
		return R(0, 0, 0, 0);

	return R(x, y, x + TILE, y + TILE);
}

static void draw_tile(struct win *w)
{
	struct rect t = tile_rect(w->tile - 1);
	int n = strlen(w->title), lw;
	char lab[12];

	fill(t.x0, t.y0, t.x1, t.y1, WHITE);
	rect(t.x0, t.y0, TILE, TILE, BLACK);
	fill(t.x0 + TILE - 2, t.y0 + 1, t.x0 + TILE - 1, t.y0 + TILE - 1, BLACK);
	fill(t.x0 + 1, t.y0 + TILE - 2, t.x0 + TILE - 1, t.y0 + TILE - 1, BLACK);
	/* (a live tile: its program's picture, not the icon under it) */
	if (!(w->flags & WF_LIVE))
		draw_icon(t.x0 + (TILE - 32) / 2, t.y0 + 3, w->icon, 0, 1);
	if (n > (TILE - 6) / FW)
		n = (TILE - 6) / FW;
	memcpy(lab, w->title, n);
	lw = n * FW;
	if (!(w->flags & WF_LIVEALL))
		ftext(t.x0 + (TILE - 1 - lw) / 2, t.y0 + 36, lab, n);
	if ((w->flags & WF_LIVE) && w->ops->tile)
		w->ops->tile(w, t.x0, t.y0);
	if (tile_held == w->tile)
		fill(t.x0 + 1, t.y0 + 1, t.x0 + TILE - 2, t.y0 + TILE - 2, INVERT);
}

#ifdef EDITOR
static int net_up(void);
static void network(void);
static void tray_check(void);
#endif

/* ---- the desktop's icons: the volumes, the Trash ---- */

#ifdef FINDER
#define DIW	84
#define DIH	58		/* (a name on two lines, in the same rows) */
#else
#define DIW	72
#define DIH	50
#endif
#define DIX	(SW - DIW - 2)
/* a name's room under an icon: its cell less a margin (the Plus's Chicago is
 * wider: "Applications", 80, on one line in an 84 cell) */
#ifdef MACPLUS
#define LABEL_IN	2
#else
#define LABEL_IN	6
#endif
#ifdef FINDER
#define NSHORT	8		/* shortcuts on the desktop, after the disks and the Trash */
#define NDICONS	(5 + NSHORT)
#else
#define NDICONS	5
#endif
#define TRASH	4

/* the volumes (a floppy in each drive: 2 internal, 3 external), the Trash */
enum { VS_EMPTY, VS_LOOK, VS_UNIX, VS_HFS, VS_NUGGET, VS_OTHER, VS_SHORT };

static struct dicon {
	char name[32];
	const char *path;		/* a Unix volume's folder */
	int icon, state, locked;
	int dim;			/* (a hard disk still mounting: grayed, not to be used) */
#ifdef FINDER
	int x, y;			/* where it is (moved by dragging: kept) */
	int tvol;			/* a shortcut's: what it opens (VS_SHORT) */
	u8 tkind;
	char tpath[100];
#endif
#ifdef FINDER
} dicons[NDICONS];	/* (filled in main: as data, its shortcuts' room was 2 KB of the
			 * file, in RAM, and as much again in the process's) */
static const struct { const char *name, *path; u8 icon, state; } dicon0[5] = {
#else
} dicons[NDICONS] = {
#endif
#ifdef UNIXHD
	{ "Nugget HD", "/hd", I_HD, VS_UNIX },
#else
	{ SYSNM, "/", I_HD, VS_UNIX },
#endif
	{ "RAM Disk", "/tmp", I_RAM, VS_UNIX },
	{ "", NULL, I_FLOPPY, VS_EMPTY },
	{ "", NULL, I_FLOPPY, VS_EMPTY },
	{ "Trash", NULL, I_TRASH, VS_UNIX },
};
static int dsel = -1;
static unsigned dpick;			/* (desktop icons, several selected: a bit each) */

#ifdef FINDER
/* a name being typed in place of an icon's label (a file's, a disk's) */
static struct {
	int on, pend, drag;		/* typing; or to start, at `at` (a slow second click);
					 * drag: a selection being dragged in it */
	long long at;
	int serial, item, desk;		/* a folder window's item, or a desktop icon */
	char buf[32];
	struct nf f;			/* (its editing: nugfield.h) */
} ren = { 0, 0, 0, 0, 0, -1, -1, "", { 0 } };

static void ren_box(int cx, int y, int left);
#endif

/* (grayed -- a disk still mounting, or its apps still being listed -- isn't
 * to be used yet) */
static int shown(int i)
{
	return dicons[i].state != VS_EMPTY && dicons[i].state != VS_LOOK && !dicons[i].dim;
}

static int desk_y(int i) { return i == TRASH ? SH - DIH - 4 : 26 + i * 58; }
#ifdef FINDER
#define dix(i)	(dicons[i].x)
#define diy(i)	(dicons[i].y)
#else
#define dix(i)	DIX
#define diy(i)	desk_y(i)
#endif

/* a name cut to fit w (into out, 16 long) */
static void fit(char *out, const char *name, int w)
{
	int n = strlen(name);

	if (n > 15)
		n = 15;
	while (n > 1 && text_w(name, n) > w)
		n--;
	memcpy(out, name, n);
	out[n] = 0;
}

/* a name cut to w on one line (out: 16), ".." at its end if it's cut */
static void cut_to(char *out, const char *s, int w)
{
	int n = strlen(s), all = n;

	if (n > 15)
		n = 15;
	while (n > 1 && text_w(s, n) > w)
		n--;
	memcpy(out, s, n);
	out[n] = 0;
	if (n < all && n > 2)
		out[n - 1] = out[n - 2] = '.';
}

/* a name on two lines of w: broken at a space if there's one in the first
 * line's room, else where it's full; the second cut, if it must be */
static void wrap2(const char *s, int w, char *l1, char *l2)
{
	int n = strlen(s), k = n > 15 ? 15 : n, b;

	while (k > 1 && text_w(s, k) > w)
		k--;
	l2[0] = 0;
	if (k >= n) {
		strcpy(l1, s);
		return;
	}
	for (b = k; b > 0 && s[b] != ' '; b--)
		;
	if (b > 0) {
		memcpy(l1, s, b);
		l1[b] = 0;
		cut_to(l2, s + b + 1, w);
	} else {
		memcpy(l1, s, k);
		l1[k] = 0;
		cut_to(l2, s + k, w);
	}
}


static int mac_ready(void);
static int has_settings(void);
static void settings_open(void);
#ifdef FINDER
static void view_menu(void);
static void view_do(int action, int arg);
static int trash_full(void);
static void empty_trash(void);
static void trash_look(void);
#endif
static int front_editor(int *sel);
static void editor_edit(int copy);
static void close_editors(void (*k)(void));
static void do_restart(void);
#ifdef ROOMCHECK
static int doom_arm(void);	/* (ROOMCHECK's: "Boot into DOOM") */
#endif
static int drag_hl(void);

/* ---- the menu bar ---- */

#ifdef AMIGA
#define MITEM_H		18	/* (Topaz's 16 rows, and a little) */
#else
#define MITEM_H		16
#endif
#ifdef FINDER
#define NMENUS		5
#else
#define NMENUS		4
#endif
enum { A_NONE, A_ABOUT, A_SETTINGS, A_RESTART, A_SHUTDOWN, A_QUIT, A_APP, A_EJECT, A_INIT,
       A_COPY, A_PASTE, A_SDK, A_PFAPP, A_SUB, A_VIEW, A_SORT, A_EMPTY, A_ARRANGE,
       A_APPITEM, A_APPSW, A_TERMITEM, A_WINITEM, A_FORCEQUIT, A_CPU, A_SYSINFO };
static int force_quit_any(void);	/* (anything to stop) */
static void force_quit(void);

/* apps of their own (the SDK's, in /apps) */
static void sdk_scan(void);
static void sdk_run(int i);
static int is_app_file(const char *path);
static int app_launch(const char *path, const char *run);
#ifdef APPDISK
static void app_launch_wait(const char *path);
#endif
static const char *app_arg;		/* (app_launch: an argument for it, once) */
#ifdef APPDISK
static void edit_text(const char *doc, int unix_, const char *title);
static int pic_open(const char *doc, const char *name, int typed);
static int wp_open(const char *doc, const char *name, int unix_);
static void pf_apps_scan(int d);
static void pf_gone(int vol);
static void pf_at(char *l);
static int pf_has(const char *name);
static int pf_find(const char *name);
static void pfc_touched(const char *cmd);
static int pfc_free_unused(const char *keep);
static void pfc_trim(void);
static void menu_pics_free(void);
static void pf_run(const char *loc, const char *name, const char *arg);
#define NPF	32
static char pf_apps[NPF][32];	/* the ProFile's Applications and Games (pf_apps_scan) */
static int pf_vol = 2;		/* (the apps disk: the ProFile; on the Plus, the disk
				 * with an Applications folder, else one with Games --
				 * where NugPrefs is kept, and an app's "@0") */
static char pf_dir[NPF];	/* (which: 0 Applications, 1 Games) */
static long pf_size[NPF];	/* (each one's file, in bytes: its copy's room) */
static char pf_from[NPF];	/* (the disk each is on: the Plus's, Apps and Games
				 * floppies, one in each drive) */
static int npf;
static const char *const pf_dirs[2] = { "Applications", "Games" };
#endif
#ifdef MMUMAC
#define NSDK_MAX	64		/* (the NeXT, the SE/30: all the apps, from /apps --
					 * and the terminal programs packages add) */
#else
#define NSDK_MAX	8
#endif
static char sdk_names[NSDK_MAX][32];
static int nsdk;
#ifdef MMUMAC
/* a terminal program's launcher in /apps (a package's: htop, vim): a script
 * ending "#NUGTRM", its "# NugTerm: CATEGORY" line its menu; opened in
 * NugTerm, which closes when it quits */
#define NT_TRAILER	"#NUGTRM\n"
static signed char sdk_term[NSDK_MAX];	/* (-1 an app; else 1 + its category, or 0 none) */
#endif

struct mitem {
	char label[32];
	u8 action, arg, enabled;
	char key;			/* its Command-key, shown at the right */
	u8 check;			/* (a check mark at its left) */
};

#ifdef APPMENUS
/*
 * The bar's titles, as what's in front has them: the triangle, then for an
 * app (or a terminal) its application menu (BK_SWITCH: its name, bold:
 * About, Minimize, Quit) and its menus (BK_APP + its menu; a terminal's
 * BK_TERM + 0 File, 1 Edit) -- or for the desktop its own (1-4, by those
 * numbers).
 */
#define NBAR		10
#define BK_APP		0x40
#define BK_SWITCH	0x80
#define BK_TERM		0x20
#define BK_WIN		0x10		/* a built-in app's own menu (its win_ops' mnames) */
static int menu_pre_next;		/* (menus drawn ahead: menu_prerender) */
static const char *const desk_titles[NMENUS] = { NULL, "Apps", "Disk", "Edit", "View" };
static const char *mtitles[NBAR] = { NULL, "Apps", "Disk", "Edit", "View" };
static u8 bar_k[NBAR] = { 0, 1, 2, 3, 4 };
static int nbar = NMENUS;
#define NTITLES		nbar
#elif defined(FINDER)
static const char *const mtitles[NMENUS] = { NULL, "Apps", "Disk", "Edit", "View" };	/* 0: the triangle */
#else
static const char *const mtitles[NMENUS] = { NULL, "Apps", "Disk", "Edit" };	/* 0: the triangle */
#endif
#ifndef NTITLES
#define NTITLES		NMENUS
#define NBAR		NMENUS
#endif
static int mtitle_x[NBAR + 1], mtitle_w[NBAR + 1];	/* (NBAR: the CPU menu's) */
#define MT_CPU	NBAR
#ifdef MMUMAC
static struct mitem mitems[40];		/* (room for all the apps) */
#else
static struct mitem mitems[20];
#endif
static int menu_n, menu_x, menu_y = MBH - 1, menu_w, menu_h;
static struct win *menu_owner;	/* whose menu: NULL the menu bar's */
static int open_menu = -1, menu_hot = -1, menu_tracking, menu_sticky;
static pixb *menu_under;		/* what's under the open menu */
static int under_bx, under_bw;	/* its bytes: from, how many */

/* the apps (built in), as the Apps menu lists them, in order */
static void new_terminal(void);
static void nugmon(void);
static void eyes(void);
static void about(void);
#ifdef MACPLUS
static void nuginstall(void);
#ifdef FLOPPIES
static void floppysaver(void);
#endif
#endif
#ifdef EDITOR
static void nugedit(void);
static void settings(void);
#endif

static const struct app {
	const char *name;
	void (*run)(void);
} apps[] = {
#ifdef EDITOR
#endif
	{ "Eyes", eyes },
#ifdef FLOPPIES
	{ "FloppySaver", floppysaver },
#endif
#ifdef EDITOR
	{ "NugEdit", nugedit },
#endif
#ifdef MACPLUS
	{ "NuggetInstall", nuginstall },
#endif
	{ "NugMon", nugmon },
	{ "NugTerm", new_terminal },
};
#define NAPPS	(int)(sizeof(apps) / sizeof(apps[0]))

#if defined(MACPLUS) && defined(APPDISK)
/* one of the desktop's own apps (the Apps menu: before a disk's copy) */
static int builtin_app(const char *name)
{
	int i;

	for (i = 0; i < NAPPS; i++)
		if (!strcasecmp(apps[i].name, name))
			return 1;
	return 0;
}
#endif

static int mitem_h(const struct mitem *m)
{
	return m->label[0] ? MITEM_H : 8;	/* "" is a separator */
}

static void add_mitem(const char *label, int action, int arg, int enabled)
{
	struct mitem *m;

	if (menu_n >= (int)(sizeof(mitems) / sizeof(mitems[0])))
		return;
	m = &mitems[menu_n++];
	strncpy(m->label, label, sizeof(m->label) - 1);
	m->label[sizeof(m->label) - 1] = 0;
	m->action = action;
	m->arg = arg;
	m->enabled = enabled;
	m->key = 0;
	m->check = 0;
}

#ifdef APPMENUS
static void app_menu_build(int m);
static void switch_menu(void);
static void term_menu_build(int m);
static void win_menu_build(int m);
#endif
static void build_menu_desk(int which);

#ifdef CPU_MENU
static void cpu_menu_build(void);
static void draw_cpu_icon(int inv);
#endif

static void build_menu(int which)
{
	menu_n = 0;
#ifdef CPU_MENU
	if (which == MT_CPU) {
		cpu_menu_build();
		return;
	}
#endif
#ifdef APPMENUS
	if (bar_k[which] & BK_SWITCH) {
		switch_menu();
		return;
	}
	if (bar_k[which] & BK_APP) {
		app_menu_build(bar_k[which] & 0x3f);
		return;
	}
	if (bar_k[which] & BK_TERM) {
		term_menu_build(bar_k[which] & 0x1f);
		return;
	}
	if (bar_k[which] & BK_WIN) {
		win_menu_build(bar_k[which] & 0x0f);
		return;
	}
	which = bar_k[which];
#endif
	build_menu_desk(which);
}

static int drive_hd;		/* drive 1 a hard disk (below) */

/*
 * The Apps menu's apps: the built-in ones, /apps' (the SDK's), and
 * (APPDISK) the apps disk's, each with its kind -- a menu of its own (the
 * Apps menu's Accessories, Games ...), or -1: the Apps menu's own. A game
 * on the disk (its Games folder) is a game; the rest by name (app_cats);
 * one not named there, the Apps menu's.
 */
#ifdef APPDISK
enum { C_ACC, C_GAMES, C_NET, C_SYS, C_UTIL, C_DEV, NCAT };
static const char *const cat_names[NCAT] = { "Accessories", "Games", "Internet", "System", "Utilities",
					      "Developer" };	/* (a menu only when it has apps: sorted by name) */
static const struct { const char *name; u8 cat; } app_cats[] = {
	{ "Calculator", C_ACC }, { "Eyes", C_ACC }, { "NugEdit", C_ACC }, { "Scribble", C_ACC },
	{ "NugWrite", C_ACC },
	{ "FrogSurf", C_NET }, { "FrogSurf NeXT", C_NET }, { "NugIRC", C_NET }, { "NugMUD", C_NET },
	{ "Dillo", C_NET }, { "NugMail", C_NET }, { "NugFTP", C_NET },
	{ "NugMon", C_SYS }, { "NugTerm", C_SYS }, { "Packages", C_SYS }, { "System Info", C_SYS },
	{ "FloppySaver", C_UTIL }, { "NuggetInstall", C_UTIL },
	{ "VisualLua", C_DEV },
#ifdef MMUMAC	/* (the games: in /apps with the rest -- no Games folder) */
	{ "Bricks", C_GAMES }, { "Bubbles", C_GAMES }, { "Chuck-a Puck", C_GAMES },
	{ "Doubles", C_GAMES }, { "Facets", C_GAMES }, { "GB Emu", C_GAMES },
	{ "Great Borrow Car 6", C_GAMES }, { "Landmine", C_GAMES },
	{ "Legend of Moof", C_GAMES }, { "LisaQuest", C_GAMES }, { "Solitaire", C_GAMES },
	{ "Super Action Guy", C_GAMES }, { "Time Guy 3D", C_GAMES }, { "DOOM", C_GAMES }, { "ClassiCube", C_GAMES },
#endif
};
#define NPF_OR_0	NPF

static int app_cat(const char *name)
{
	int i;

	for (i = 0; i < (int)(sizeof(app_cats) / sizeof(app_cats[0])); i++)
		if (!strcasecmp(app_cats[i].name, name))
			return app_cats[i].cat;
#ifdef UNIXHD
	{		/* (one not named here: a game if it's in Nugget HD's Games) */
		char p[80];

		p[0] = 0;
		cat(p, sizeof(p), "/hd/Games/", name, (char *)0);
		if (!access(p, F_OK))
			return C_GAMES;
	}
#endif
	return -1;
}
#else
#define NCAT		1
#define NPF_OR_0	0
static const char *const cat_names[1] = { "" };
static int app_cat(const char *name) { (void)name; return -1; }
#endif

struct appent {
	const char *name;
	u8 action, arg;
	signed char cat;
};

static int app_list(struct appent *l, int max)
{
	int i, n = 0;

	for (i = 0; i < NAPPS && n < max; i++)
		if ((strcmp(apps[i].name, "FloppySaver") || !access("/bin/floppysaver", X_OK))
#ifdef MMUMAC	/* (the Plus's installer: not the NeXT's, the SE/30's) */
		    && strcmp(apps[i].name, "NuggetInstall")
#endif
		    ) {
#ifdef APPDISK
			/* (a game on the disk: in Games, not here. The Plus: its
			 * own NugEdit, not the disk's copy -- no second program a
			 * key goes through, some 100 ms a key against 20) */
#ifdef MACPLUS
			if (pf_find(apps[i].name) >= 0 && pf_dir[pf_find(apps[i].name)] == 1)
				continue;
#else
			if (pf_has(apps[i].name))
				continue;
#endif
#endif
			l[n].name = apps[i].name, l[n].action = A_APP, l[n].arg = i;
			l[n].cat = app_cat(apps[i].name), n++;
		}
	sdk_scan();
	for (i = 0; i < nsdk && n < max; i++) {
		l[n].name = sdk_names[i], l[n].action = A_SDK, l[n].arg = i;
		l[n].cat = app_cat(sdk_names[i]);
#ifdef MMUMAC
		if (sdk_term[i] > 0)		/* (a terminal program's: its launcher says) */
			l[n].cat = sdk_term[i] - 1;
#endif
		n++;
	}
#ifdef APPDISK
	for (i = 0; i < npf && n < max; i++)
		if (strcasecmp(pf_apps[i], "Settings") && strcasecmp(pf_apps[i], "Wallpaper")
#ifdef MACPLUS
		    && (pf_dir[i] == 1 || !builtin_app(pf_apps[i]))	/* (its own, above; a game
								 * the disk's: its own's left out) */
#endif
		    ) {
			l[n].name = pf_apps[i], l[n].action = A_PFAPP, l[n].arg = i;
			l[n].cat = pf_dir[i] == 1 ? C_GAMES : app_cat(pf_apps[i]), n++;
		}
#endif
	return n;
}

#define SYSINFO_APP	"/apps/System Info"

static void build_menu_desk(int which)
{
	int i;

	if (which == 0) {
		add_mitem("About Nugget Linux...", A_ABOUT, 0, 1);
#if defined(SE30) && defined(APPDISK)
		if (!access(SYSINFO_APP, X_OK))	/* (the 68030 Macs' and up: sysinfo/) */
			add_mitem("System Info...", A_SYSINFO, 0, 1);
#endif
		add_mitem("Settings...", A_SETTINGS, 0, has_settings());
		add_mitem("Force Quit...", A_FORCEQUIT, 0, force_quit_any());
		add_mitem("", A_NONE, 0, 0);
#ifdef FINDER
		add_mitem("Empty Trash...", A_EMPTY, 0, trash_full());
		add_mitem("", A_NONE, 0, 0);
#endif
		add_mitem("Restart", A_RESTART, 0, 1);
		add_mitem("Shut Down", A_SHUTDOWN, 0, 1);
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Quit Desktop", A_QUIT, 0, 1);
	} else if (which == 1) {
		/* the apps, by name: those of a kind in a menu of their own
		 * (APPDISK: app_list, app_cats), the rest here */
		struct appent l[NAPPS + NSDK_MAX + NPF_OR_0], t;
		int n = app_list(l, (int)(sizeof(l) / sizeof(l[0]))), j, m = 0, has[NCAT];

		memset(has, 0, sizeof(has));
		for (i = 0; i < n; i++)
			if (l[i].cat < 0)
				l[m++] = l[i];
			else
				has[l[i].cat] = 1;
		for (i = 0; i < NCAT; i++)
			if (has[i]) {
				l[m].name = cat_names[i], l[m].action = A_SUB, l[m].arg = i, l[m].cat = -1;
				m++;
			}
		for (i = 1; i < m; i++)
			for (j = i; j > 0 && strcasecmp(l[j - 1].name, l[j].name) > 0; j--)
				t = l[j], l[j] = l[j - 1], l[j - 1] = t;
		for (i = 0; i < m; i++)
			add_mitem(l[i].name, l[i].action, l[i].arg, 1);
	} else if (which == 2) {
		static const char *const dev[2] = { "/dev/fd0", "/dev/fd1" };
		static const char *const where[2] = { "Internal", "External" };
		char l[48];
		int d, sep = 0;

#ifdef PROFILE
		if (shown(2)) {		/* the ProFile: erased, not ejected */
			l[0] = 0;
			cat(l, sizeof(l), dicons[2].state == VS_HFS ? "Erase \"" : "Initialize \"",
			    dicons[2].state == VS_HFS ? dicons[2].name : DISKNM, "\"...", (char *)0);
			add_mitem(l, A_INIT, 2, mac_ready());
		}
		(void)dev;
		(void)where;
		(void)d;
		(void)sep;
#else
		/* a drive's items together, a separator between the drives */
		for (d = 0; d < 2; d++) {
			struct dicon *v = &dicons[2 + d];
			int in = shown(2 + d), mac = 0;

			mac = mac_ready();
			if (access(dev[d], F_OK) || (d && drive_hd))
				continue;	/* (a hard disk, in drive 1's place: neither) */
			if (sep++)
				add_mitem("", A_NONE, 0, 0);
			l[0] = 0;
			if (v->state == VS_HFS)
				cat(l, sizeof(l), "Eject \"", v->name, "\"", (char *)0);
			else
				cat(l, sizeof(l), "Eject ", where[d], " Disk", (char *)0);
			add_mitem(l, A_EJECT, 2 + d, mac && in);
			l[0] = 0;
			if (v->state == VS_HFS)
				cat(l, sizeof(l), "Erase \"", v->name, "\"...", (char *)0);
			else
				cat(l, sizeof(l), "Initialize ", where[d], " Disk...", (char *)0);
			add_mitem(l, A_INIT, 2 + d, mac && in);
		}
#endif
		if (!menu_n)
			add_mitem("No Disk Drives", A_NONE, 0, 0);
#ifdef FINDER
	} else if (which == 4) {	/* View: the folder in front's */
		view_menu();
#endif
	} else {
		int sel = 0, ed = front_editor(&sel);

		add_mitem("Copy", A_COPY, 0, ed && sel);
		add_mitem("Paste", A_PASTE, 0, ed && !access("/tmp/.clipboard", F_OK));
	}
}

#if !defined(MACPLUS) || defined(SE30)
/*
 * An app's menus never under the tray (the volume, the network, the
 * clock): too many, or too long, for the room left of it, their titles go
 * closer together, then the longest is cut ("Mail..") till they fit -- each
 * still there, its menu whole (the SDK's, nugui's and VisualLua's alike).
 */
#define BAR_ROOM_CUT
static int mtitle_pad = 8;		/* (each side of a title's words) */
static u8 mtitle_cut[NBAR];		/* (a title cut to this wide: 0 whole) */
static int bar_room(void);
#endif

static void layout_bar(void)
{
	int i, x = 8;

#ifdef BAR_ROOM_CUT
	int pass, room = bar_room();

	for (pass = 0; pass < 2; pass++) {
		int tot = 8;

		mtitle_pad = pass ? 5 : 8;
		for (i = 0; i < NTITLES; i++) {
			mtitle_cut[i] = 0;
			tot += i ? str_w(mtitles[i]) + 2 * mtitle_pad : 28;
		}
		if (tot <= room)
			break;
	}
	{	/* (still too wide: the longest title cut, a little at a time) */
		int tot, guard = 200;

		do {
			int big = -1, bw = 0;

			tot = 8;
			for (i = 0; i < NTITLES; i++) {
				int tw = !i ? 0 : mtitle_cut[i] ? mtitle_cut[i] : str_w(mtitles[i]);

				tot += i ? tw + 2 * mtitle_pad : 28;
#ifdef APPMENUS
				if (i && !(bar_k[i] & BK_SWITCH) && tw > bw)
#else
				if (i && tw > bw)
#endif
					big = i, bw = tw;
			}
			if (tot <= room || big < 0 || bw <= 24)
				break;
			mtitle_cut[big] = bw - 6;
		} while (--guard);
	}
#endif
	for (i = 0; i < NTITLES; i++) {
		mtitle_x[i] = x;
#ifdef BAR_ROOM_CUT
		mtitle_w[i] = i ? (mtitle_cut[i] ? mtitle_cut[i] : str_w(mtitles[i])) + 2 * mtitle_pad : 28;
#else
		mtitle_w[i] = i ? str_w(mtitles[i]) + 16 : 28;
#endif
#ifdef APPMENUS
		if (bar_k[i] & BK_SWITCH)
			mtitle_w[i]++;		/* (bold) */
#endif
		x += mtitle_w[i];
	}
}

/* where the Mac has its apple: a triangle, point down */
static const u16 tri_bits[12] = {
	0xFFF8, 0x7FF0, 0x7FF0, 0x3FE0, 0x3FE0, 0x1FC0,
	0x1FC0, 0x0F80, 0x0F80, 0x0700, 0x0700, 0x0200
};

/*
 * The menu bar's look (in color: Settings' "Menu bar", kept in NugPrefs):
 * BAR_LIGHT the platinum face; BAR_DARK charcoal, its text and icons
 * white; BAR_GLASS the desktop under it showing through, each color mixed
 * two parts white to one (bar_lt). bar_bg paints its background in x0-x1,
 * rows y0 to the line under it; bar_ink and bar_pset what goes over it.
 */
enum { BAR_LIGHT, BAR_DARK, BAR_GLASS };
#ifdef COLOR8
static int bar_style;
static int bar_opac = 7;		/* (Translucent's: 0-10, its white 30% to 100%) */
static int bar_lt_of = -1;		/* (bar_lt's opacity, made for) */
static u8 bar_lt[256];
#define BAR_DARKC	63		/* (0x33) */
#else
#define bar_style	BAR_LIGHT
#endif

static void pic_fill(struct rect r);

static void bar_bg(int x0, int y0, int x1)
{
#ifdef COLOR8
	if (bar_style == BAR_DARK) {
		fill_c(x0, y0, x1, MBH - 1, BAR_DARKC);
		return;
	}
	if (bar_style == BAR_GLASS) {
		struct rect r = r_and(R(x0, y0, x1, MBH - 1), clip);
		int y, x;

		if (r_empty(r))
			return;
		if (bar_lt_of != bar_opac) {	/* (each color mixed with white, 30% to 100% of it) */
			int a = 30 + 7 * bar_opac;

			for (x = 0; x < 256; x++) {
				int pr, pg, pb;

				pal8(x, &pr, &pg, &pb);
				bar_lt[x] = pal8_near((pr * (100 - a) + 255 * a) / 100, (pg * (100 - a) + 255 * a) / 100,
						      (pb * (100 - a) + 255 * a) / 100);
			}
			bar_lt_of = bar_opac;
		}
#ifdef WALLPICS
		if (desk_pic)
			pic_fill(r);
		else
#endif
			fill(r.x0, r.y0, r.x1, r.y1, DESK);
		for (y = r.y0; y < r.y1; y++) {
			u8 *d = fb[y * stride].p;

			for (x = r.x0; x < r.x1; x++)
				d[x] = bar_lt[d[x]];
		}
		return;
	}
	if (OSX) {			/* (OS-EX's: pinstriped) */
		int y;

		for (y = y0; y < MBH - 1; y++)
			fill_c(x0, y, x1, y + 1, (y & 1) ? C_LITE : C_WHITE);
		return;
	}
#endif
	fill(x0, y0, x1, MBH - 1, FACE);
}

#define bar_ink()	(bar_style == BAR_DARK ? WHITE : BLACK)
#define bar_pset()	(bar_style == BAR_DARK ? P_CLR : P_SET)

#ifdef NATIVE
/* a bitmap's set pixels in color c (the clip's, the surface's) */
static void blit_c(int x, int y, int w, int h, const u16 *bits, pix c)
{
	int r, k, words = (w + 15) / 16;

	for (r = 0; r < h; r++) {
		if (y + r < clip.y0 || y + r >= clip.y1)
			continue;
		for (k = 0; k < w; k++)
			if (bits[r * words + k / 16] & (0x8000 >> (k & 15)) &&
			    x + k >= clip.x0 && x + k < clip.x1 && x + k >= 0 && x + k < surf_w)
				fb[(y + r) * stride + ((x + k) >> 3)].p[(x + k) & 7] = c;
	}
}
#endif

static void draw_title(int i, int inv)
{
	int x = mtitle_x[i], w = mtitle_w[i];

#ifdef CPU_MENU
	if (i == MT_CPU) {
		draw_cpu_icon(inv);
		return;
	}
#endif
#ifdef NATIVE		/* (the NeXT's: purple; the color Macs': red) */
	if (i == 0) {
#ifdef COLOR8
		if (inv)
			fill_c(x, 1, x + w, MBH - 1, C_HILITE);
		else
			bar_bg(x, 1, x + w);
#else
		fill_c(x, 1, x + w, MBH - 1, inv ? C_ACCENT : C_WHITE);
#endif
#ifdef COLOR8
#endif
		blit_c(x + (w - 13) / 2, (MBH - 12) / 2, 13, 12, tri_bits, inv ? C_WHITE :
#ifdef COLOR8
		       OSX ? C_HILITE :
#endif
		       C_ACCENT);
		return;
	}
#endif
	if (inv)
		fill(x, 1, x + w, MBH - 1, HILITE);
	else
		bar_bg(x, 1, x + w);
	if (i == 0)
		blit(x + (w - 13) / 2, (MBH - 12) / 2, 13, 12, tri_bits, inv ? P_CLR : bar_pset());
	else {
		const char *t = mtitles[i];
		int tx = x + 8;
#ifdef BAR_ROOM_CUT
		char cut[16];

		tx = x + mtitle_pad;
		if (mtitle_cut[i]) {
			cut_to(cut, t, mtitle_cut[i]);
			t = cut;
		}
#endif
#ifdef COLOR8
		if (COPE && !inv && bar_style != BAR_DARK) {	/* (Cope-ium's: red) */
			text_ink(tx, (MBH - font_h) / 2, t, C_ACCENT);
#ifdef APPMENUS
			if (bar_k[i] & BK_SWITCH)
				text_ink(tx + 1, (MBH - font_h) / 2, t, C_ACCENT);
#endif
			return;
		}
#endif
		text(tx, (MBH - font_h) / 2, t, inv ? WHITE : bar_ink());
#ifdef APPMENUS
		if (bar_k[i] & BK_SWITCH)	/* (the application's name: bold, twice) */
			text(tx + 1, (MBH - font_h) / 2, t, inv ? WHITE : bar_ink());
#endif
	}
}

static char clock_text[12];

/* the network: an Ethernet socket left of the clock, gray when nothing's
 * connected (the set's: it has networking); a click opens Network */
#define TRAY_X	(SW - 90 - 22)
#define TRAY_W	16
#ifdef EDITOR
static int tray_shown = -1;
#endif

#ifdef SND_PANEL
/* the volume: a speaker left of the network's, its waves as loud as it is
 * (a cross: none); a click, a slider under it (vol_*, by the sound code) */
#define VOL_X	(TRAY_X - 24)
static int snd_vol = 5;
static int vol_open;			/* the slider showing */
#define VOL_UP	vol_open

/* the speaker as loud as v is (0-7): its 16 x 12 bits */
static void vol_bits(u16 *b, int v)
{
	static const u16 spk[12] = { 0x0000, 0x0400, 0x0C00, 0x1C00, 0xFC00, 0xFC00,
				     0xFC00, 0xFC00, 0x1C00, 0x0C00, 0x0400, 0x0000 };
	static const u16 wv[4][12] = {
		{ 0x0000, 0x0000, 0x0000, 0x0084, 0x0048, 0x0030, 0x0030, 0x0048, 0x0084 },	/* (none) */
		{ 0x0000, 0x0000, 0x0000, 0x0000, 0x0100, 0x0080, 0x0080, 0x0100 },
		{ 0x0000, 0x0000, 0x0040, 0x0020, 0x0010, 0x0010, 0x0010, 0x0010, 0x0020, 0x0040 },
		{ 0x0008, 0x0004, 0x0002, 0x0002, 0x0002, 0x0002, 0x0002, 0x0002, 0x0002, 0x0002,
		  0x0004, 0x0008 } };
	int n = v ? (v + 2) / 3 : 0, i, k;	/* (1-7: one wave to three) */

	for (i = 0; i < 12; i++) {
		b[i] = spk[i];
		for (k = n ? 1 : 0; k <= n; k++)
			b[i] |= wv[k][i];
	}
}

static void draw_vol_icon(void)
{
	u16 b[12];

	vol_bits(b, snd_vol);
	if (vol_open)
		fill(VOL_X - 3, 1, VOL_X + 19, MBH - 1, HILITE);
	else
		bar_bg(VOL_X - 3, 1, VOL_X + 19);
	blit(VOL_X, (MBH - 12) / 2, 16, 12, b, vol_open ? P_CLR : bar_pset());
}
#endif

#ifndef SND_PANEL
#define VOL_UP	0
#endif

#ifdef CPU_MENU
/*
 * The processor: on a Mac the PowerPC card fits (the LC and Performa 475
 * and 575, the Quadra 605 -- the Color Classic's LC 575 board; the 68040
 * can't see the card, so by the model), and on the 601 itself, its name
 * left of the speaker, "68K" or "PPC"; pressed, a menu of the two, the
 * one running checked. The other chosen: an alert, then PRAM $B0's bit 0
 * set as cpuswitch sets it, the Cuda's power-up time 5 s ahead (cudawake),
 * and a shutdown -- the card reads $B0 only from a cold start.
 */
#ifdef __powerpc__
#define CPU_PPC	1
#else
#define CPU_PPC	0
#endif
#define CPU_W	34
#define CPU_X	(VOL_X - 3 - 6 - CPU_W)
static int cpu_on = -1;			/* (-1: not looked yet) */
static int cpu_to;			/* the one chosen, till its alert's answer */

static const char *mac_model(void);

static int cpu_menu_on(void)
{
	if (cpu_on < 0) {
		const char *m = mac_model();

		cpu_on = access("/dev/nvram", R_OK | W_OK) == 0 &&
			 (CPU_PPC || strstr(m, "575") || strstr(m, "475") || strstr(m, "605") ||
			  strstr(m, "Color Classic") || getenv("NUGDESK_CPUMENU"));	/* (that: a test's) */
		mtitle_x[MT_CPU] = CPU_X;
		mtitle_w[MT_CPU] = CPU_W;
	}
	return cpu_on;
}

static void draw_cpu_icon(int inv)
{
	const char *t = CPU_PPC ? "PPC" : "68K";

	if (!cpu_menu_on())
		return;
	if (inv)
		fill(CPU_X, 1, CPU_X + CPU_W, MBH - 1, HILITE);
	else
		bar_bg(CPU_X, 1, CPU_X + CPU_W);
	text(CPU_X + (CPU_W - str_w(t)) / 2, (MBH - font_h) / 2, t, inv ? WHITE : bar_ink());
}

static void cpu_menu_build(void)
{
	add_mitem("68K: Motorola 68040", A_CPU, 0, 1);
	mitems[menu_n - 1].check = !CPU_PPC;
	add_mitem("PPC: PowerPC 601", A_CPU, 1, 1);
	mitems[menu_n - 1].check = CPU_PPC;
}

static void alert(const char *msg, const char *b0, const char *b1, void (*done)(int yes));
static void close_editors(void (*then)(void));
static void do_shutdown(void);

/* PRAM $B0's bit 0 (/dev/nvram, at 176) set to to, the Cuda to power on
 * again, then off */
static void do_cpu_switch(void)
{
	int fd = open("/dev/nvram", O_RDWR);
	unsigned char b;
	pid_t p;

	if (fd >= 0) {
		if (lseek(fd, 0xB0, SEEK_SET) == 0xB0 && read(fd, &b, 1) == 1) {
			b = (b & ~1) | cpu_to;
			if (lseek(fd, 0xB0, SEEK_SET) == 0xB0)
				(void)!write(fd, &b, 1);
		}
		close(fd);
	}
	sync();
	if ((p = fork()) == 0) {
		execl("/usr/bin/cudawake", "cudawake", "5", (char *)NULL);
		_exit(1);
	}
	if (p > 0)
		waitpid(p, NULL, 0);
	do_shutdown();
}

static void cpu_ok(int yes)
{
	if (yes)
		close_editors(do_cpu_switch);
}

/* to: 0 the 68040, 1 the 601 */
static void cpu_ask(int to)
{
	if (to == CPU_PPC)
		return;
	cpu_to = to;
	alert(to ? "Restart with the PowerPC 601? The Macintosh turns off, then on again by itself "
		   "(if it doesn't, press its power key)."
		 : "Restart with the 68040? The Macintosh turns off, then on again by itself "
		   "(if it doesn't, press its power key).",
	      "Cancel", "Restart", cpu_ok);
}
#endif

#ifdef BAR_ROOM_CUT
/* the menus' room: to the tray's left, a gap kept */
static int bar_room(void)
{
#ifdef CPU_MENU
	if (cpu_menu_on())
		return CPU_X - 10;
#endif
#ifdef SND_PANEL
	return VOL_X - 3 - 10;
#elif defined(EDITOR)
	return TRAY_X - 10;
#else
	return SW - 14 - 70 - 10;	/* (the clock's) */
#endif
}
#endif

static void draw_tray(void)
{
#ifdef SND_PANEL
	draw_vol_icon();
#endif
#ifdef CPU_MENU
	draw_cpu_icon(open_menu == MT_CPU);
#endif
#ifdef EDITOR
	static const u16 jack[12] = {
		0x0000, 0x0000, 0x0838, 0x1C38, 0x3E38, 0x7F38, 0x1CFE, 0x1C7C, 0x1C38, 0x1C10, 0x0000, 0x0000 };
	u16 b[12];
	int i;

	for (i = 0; i < 12; i++)
		b[i] = tray_shown ? jack[i] : jack[i] & (i & 1 ? 0x5555 : 0xAAAA);
	blit(TRAY_X, (MBH - 12) / 2, 16, 12, b, bar_pset());
#endif
}

static void draw_menubar(void)
{
	int i;

	bar_bg(0, 0, SW);
#ifdef COLOR8
	if (bar_style == BAR_LIGHT)
		fill_c(0, 0, SW, 1, C_WHITE);	/* (lit along its top) */
#endif
	fill(0, MBH - 1, SW, MBH, BLACK);
	for (i = 0; i < NTITLES; i++)
		draw_title(i, i == open_menu);
	text(SW - 14 - str_w(clock_text), (MBH - font_h) / 2, clock_text, bar_ink());
	draw_tray();
}

/* ---- the desktop: its gray, its icons, the tiles ---- */

#ifdef COLOR8
static struct rect dk_trash_rect(void);
static void thumb_take(struct win *w);
static struct rect dk_win_rect(struct win *w);
static void dk_zoom(struct rect a, struct rect b, int ms);
static void dk_layout(int mx_);
static void dock_refresh(void);
#endif
static struct rect dicon_rect(int i)
{
#if defined(COLOR8) && defined(FINDER)
	if (i == TRASH && DOCK_SHOWN)	/* (the Dock's, while it's up) */
		return dk_trash_rect();
#endif
	return R(dix(i), diy(i), dix(i) + DIW, diy(i) + DIH);
}

#ifdef FINDER
/* a shortcut's arrow, in the corner of its icon (at x, y): on the desktop,
 * and in the Trash */
static void short_arrow(int x, int y)
{
	static const u16 arrow[9] = { 0xff80, 0x8080, 0x9e80, 0x8680, 0x8a80, 0x9280,
				      0xa080, 0x8080, 0xff80 };

	blit(x, y + 23, 9, 9, arrow, P_COPY);
}
#endif

static void draw_desk_icon(int i)
{
	char l[16], l2[16];
	int sel = i == dsel || i == drag_hl() || (dpick >> i & 1);

#if defined(FINDER) && !defined(MACPLUS)
	wrap2(dicons[i].name, DIW - LABEL_IN, l, l2);
#else
	/* (the Plus: one line -- Chicago's taller, the screen shorter) */
	fit(l, dicons[i].name, DIW - LABEL_IN);
	l2[0] = 0;
#endif
	if (dicons[i].dim)
		draw_icon_dim(dix(i) + (DIW - 32) / 2, diy(i), dicons[i].icon);
	else
		draw_icon(dix(i) + (DIW - 32) / 2, diy(i), dicons[i].icon, sel, 0);
#ifdef FINDER
	if (dicons[i].state == VS_SHORT)
		short_arrow(dix(i) + (DIW - 32) / 2, diy(i));
	if (ren.on && ren.serial == 0 && ren.desk == i) {
		ren_box(dix(i) + DIW / 2, diy(i) + 34, 0);
		return;
	}
#endif
	draw_label(dix(i) + DIW / 2, diy(i) + 34, l, sel);
	if (l2[0])
		draw_label(dix(i) + DIW / 2, diy(i) + 35 + font_h, l2, sel);
	if (dicons[i].dim) {		/* (its name grayed too: as a menu's item can't be) */
		int w = max(str_w(l), str_w(l2));

		fill(dix(i) + DIW / 2 - w / 2, diy(i) + 34, dix(i) + DIW / 2 + w / 2 + 1,
		     diy(i) + 35 + font_h * (l2[0] ? 2 : 1), DIM);
	}
}

#ifdef APPMENUS
static void bar_draw(void);
#endif

static void draw_desktop(void)
{
	int i;

#ifdef WALLPICS
	if (desk_pic)
		pic_fill(R(0, MBH, SW, SH));
	else
#endif
	fill(0, MBH, SW, SH, DESK);
	for (i = 0; i < NDICONS; i++)
		if ((shown(i) || dicons[i].dim) && !r_empty(r_and(clip, dicon_rect(i))) &&
		    !(i == TRASH && DOCK_SHOWN))
			draw_desk_icon(i);
	for (i = 0; i < nwins; i++)
		if (wins[i]->tile && !r_empty(r_and(clip, tile_rect(wins[i]->tile - 1))))
			draw_tile(wins[i]);
#ifdef APPMENUS
	bar_draw();
#endif
}

/* a window's part in r: its frame, and its content */
static void draw_win_part(struct win *w, struct rect r)
{
	struct rect c = r_and(r, w_content(w));

	clip = r;
	if (!(w->flags & WF_PLAIN))
		draw_frame(w);
	if (!r_empty(c)) {
		clip = c;
		w->ops->draw(w, c);
	}
}

/*
 * Everything in r drawn again, each pixel once: from the front window
 * back, each into what's left of r that the ones in front don't cover,
 * then the desktop and the menu bar into the rest.
 */
#define MAXR	64

static int desk_only;		/* (repaint: the desktop only, the windows left as they are) */

/*
 * (A menu open: what's under it was kept, to be put back when it closes --
 * drawn over meanwhile, it was put back out of date, and the desktop drawn
 * over the menu: so the area's kept, and drawn after.)
 */
static struct rect rep_pend;

/*
 * Everything drawn off the screen first, in a band of the screen's rows,
 * and then put there in one go: drawn on the screen itself, an area showed
 * blank (filled white) before what's on it came back -- a field flashed at
 * each key typed, a window was seen drawn again for any change. So only
 * the pixels that change are ever seen to. (The Plus: the whole screen's
 * height at once, 22 KB; the Lisa, short of memory: 128 rows at a time.)
 */
#ifdef MACPLUS
#define BATCH_ROWS	SH
#else
#define BATCH_ROWS	128
#endif
static pixb *band_buf;		/* BATCH_ROWS of the screen's */
#if defined(NATIVE) && !defined(COLOR8)
#define NO_BANDS	1	/* (none: the screen's picture is put on the screen
				 * only as nx_present does, all of a change at once.
				 * The color desktop bands as the 1-bit ones: drawn on
				 * the screen itself, a Dock's or a frame's layers each
				 * showed in turn -- the Dock flickered) */
#else
#define NO_BANDS	0
#endif
static int banding;
static struct rect rep_after;
static int rd_lost;		/* (repaint_draw: a piece left undrawn, too many) */
#ifdef COLOR8
static int lease_in(struct rect r);
#define BAND_FRESH(s)	(!lease_in(s))
#else
#define BAND_FRESH(s)	0
#endif

static void repaint_draw(struct rect r);
static void frames_over(struct rect r);
#ifdef COLOR8
static void dock_draw(struct rect r);
#endif
static void band_put(const pixb *band, struct rect r);
#if defined(COLOR8) && defined(MACPLUS)
static void kc_in_band(pixb *band, struct rect r, int out);
/*
 * (a long redraw -- a theme's, the whole screen: seconds on the IIfx's
 * NuBus card) the pointer held only while a band's copied in and while
 * it's put (kc_in_band's two ends), the kernel's to move while it's drawn
 * in memory: never frozen. Where it was in the band, what was under it
 * (in); where it is when it's put, it again (out).
 */
static void kc_take(void)
{
	static long long sync_ms;

	if (kc_band && kc && !kc_held) {
		/* (a live drag on the IIfx's card: each move's redraw longer
		 * than the pointer's time between -- the kernel never at a
		 * blank with it let go, the pointer left where the drag began.
		 * Behind for 40 ms: a blank's time to catch up, at most) */
		if (!kc_user && kc->on) {
			long long t = now_ms();
			int k;

			for (k = 0; k < 12 && (kc->dx != kc->x - kc->hotx || kc->dy != kc->y - kc->hoty); k++) {
				if (k == 0 && t - sync_ms < 40)
					break;
				usleep(2000);
			}
			if (kc->dx == kc->x - kc->hotx && kc->dy == kc->y - kc->hoty)
				sync_ms = now_ms();
		}
		mpc_busy(kc);
		kc_held = 1;
	}
}

static void kc_let(void)
{
	if (kc_band && kc && kc_held && !kc_user) {
		kc_held = 0;
		mpc_done(kc);
	}
}
#endif

/* (the outlines on the screen now -- a window dragged or sized, a tile:
 * drawn by inverting, so anything drawn under one while it's there (an
 * app's window, its list redrawn as its other window's sized over it) is
 * taken off first and put back after: inverted again over the new, it was
 * left there in lines) */
static struct rect outl[4];
static int noutl;
static void outline_xor(int x, int y, int w, int h);
static void repaint_(struct rect r);

#ifdef SND_PANEL
static void osd_after(struct rect r);
#endif

static void repaint(struct rect r)
{
	static int depth;	/* (one inside another -- what was asked for while
				 * drawing -- the outermost's to take them off) */
	int i;

	if (!noutl || depth) {
		repaint_(r);
#ifdef SND_PANEL
		if (!depth)
			osd_after(r);
#endif
		return;
	}
	depth++;
	for (i = 0; i < noutl; i++)
		outline_xor(outl[i].x0, outl[i].y0, outl[i].x1 - outl[i].x0, outl[i].y1 - outl[i].y0);
	repaint_(r);
	for (i = 0; i < noutl; i++)
		outline_xor(outl[i].x0, outl[i].y0, outl[i].x1 - outl[i].x0, outl[i].y1 - outl[i].y0);
	depth--;
#ifdef SND_PANEL
	osd_after(r);
#endif
}

#if (!defined(MACPLUS) || defined(SE30)) && !defined(NATIVE) && !defined(AMIGA)
static int pb;				/* (repaint_'s: the pointer drawn in its bands) */
static u8 pb_under[16][3], pb_m[16][3];

/* the pointer, where it is, drawn into the band s (fb its rows now): what
 * it covers kept, as ptr_show keeps it */
static void ptr_band(struct rect s)
{
	int x = under_px, y = under_y, row, b;
	int near = lease_in(R(x - 8, y, x + 32, y + 16));

	for (row = max(y, max(s.y0, 0)); row < min(y + 16, min(s.y1, SH)); row++) {
		int r = row - y;
		unsigned int m = (unsigned int)pshape->mask[r] << 8 >> (x & 7);
		unsigned int v = (unsigned int)pshape->ink[r] << 8 >> (x & 7);

		for (b = 0; b < 3; b++) {
			int bx = (x >> 3) + b;
			u8 *p, bm = m >> (16 - 8 * b), bv = v >> (16 - 8 * b);

			if (bx < 0 || bx >= STRIDE)
				continue;
			if (near)
				bm &= ~ptr_lease_bits(row, bx);	/* (over a leased window: its app's) */
			p = fb + row * STRIDE + bx;
			pb_under[r][b] = *p;
			pb_m[r][b] = bm;
			*p = (*p & ~bm) | (bv & bm);
		}
	}
}
#endif

#if defined(COLOR8) && defined(MACPLUS)
#define VSHQ(x)	(vsh_quiet = 1, (x), vsh_quiet = 0)
static int vsh_use(void);
static void vsh_read(u8 *dst, int y, int x0, int x1);
/* (a row's columns bx0..bx1 read from the screen to d: by the copy where
 * it's known, a NuBus card's) */
#define SCR_READ(d, y, bx0, bx1) \
	(vsh_use() ? vsh_read((u8 *)(d), (y), (bx0) * 8, (bx1) * 8) : \
		     (void)scr_cpy((d), scr_fb + (y) * STRIDE + (bx0), ((bx1) - (bx0)) * sizeof(pixb)))
#else
#define VSHQ(x)	(x)
#define SCR_READ(d, y, bx0, bx1) \
	scr_cpy((d), scr_fb + (y) * STRIDE + (bx0), ((bx1) - (bx0)) * sizeof(pixb))
#endif

static void repaint_(struct rect r)
{
	int y, bx0, bx1;

	r = r_and(r, R(0, 0, SW, SH));
	if (banding) {			/* (asked for while drawing: after) */
		if (!r_empty(r))
			rep_after = r_empty(rep_after) ? r :
				    R(min(rep_after.x0, r.x0), min(rep_after.y0, r.y0),
				      max(rep_after.x1, r.x1), max(rep_after.y1, r.y1));
		return;
	}
	if (r_empty(r) || open_menu >= 0 || VOL_UP || fb != scr_fb || stride != STRIDE || NO_BANDS ||
#ifdef AMIGA
	    !(band_buf = (pixb *)A500_BAND_ADDR)) {
#else
	    (!band_buf && !(band_buf = malloc(BATCH_ROWS * STRIDE * sizeof(pixb))))) {
#endif
		repaint_draw(r);
		return;
	}
#if (!defined(MACPLUS) || defined(SE30)) && !defined(NATIVE) && !defined(AMIGA)
	/* (the pointer over it: drawn into the bands too, as they're put on
	 * the screen -- taken off first and put back after, it was off the
	 * screen between, and flickered each time an app drew under it:
	 * Sketch's lines, drawn where the pointer is) */
	{
		int want = 0;

		if (ptr_on && !cap_win && under_px == mx - pshape->hx && under_y == my - pshape->hy) {
			struct rect P = R(under_x, under_y, under_x + 24, under_y + 16);

			if (!r_empty(r_and(r, P))) {
				r = r_and(R(min(r.x0, P.x0), min(r.y0, P.y0), max(r.x1, P.x1), max(r.y1, P.y1)),
					  R(0, 0, SW, SH));
				want = 1;
			}
		}
		VSHQ(ptr_hide_r(r));
		/* (set after: a lease taken back there reads its app, whose
		 * changes may be repainted meanwhile -- pb theirs then) */
		pb = want;
		memset(pb_m, 0, sizeof(pb_m));
	}
#else
#if defined(COLOR8) && defined(MACPLUS)
	kc_band = !!kc;
#endif
	VSHQ(ptr_hide_r(r));
#endif
	bx0 = r.x0 >> 3;
	bx1 = (r.x1 + 7) >> 3;
	for (y = r.y0; y < r.y1; y += BATCH_ROWS) {
		struct rect s = R(r.x0, y, r.x1, min(r.y1, y + BATCH_ROWS));
		int i;

		int fresh = (desk_only && !nwins) || BAND_FRESH(s), tries;

		for (tries = 0; tries < 2; tries++) {
#if defined(COLOR8) && defined(MACPLUS)
			kc_take();
#endif
#ifdef AMIGA
			rom_band_y = s.y0;
			if (rom_gfx && !fresh) {
				rom_copy(&rom_scr, bx0 * 8, s.y0, &rom_band, bx0 * 8, 0,
					 (bx1 - bx0) * 8, s.y1 - s.y0);
				fresh = 2;	/* (copied, so not again below) */
			}
#endif
			for (i = s.y0; i < s.y1 && !fresh; i++)	/* (its columns only --
					 * none, all of it drawn: the desktop alone, no
					 * windows to keep; in color, no leased window
					 * there -- the screen's memory slow to read, a
					 * Dock's move or a window's drag a third faster) */
				SCR_READ(band_buf + (i - s.y0) * STRIDE + bx0, i, bx0, bx1);
#if defined(COLOR8) && defined(MACPLUS)
			kc_in_band(band_buf, s, 0);
			kc_let();	/* (the pointer the kernel's while it's drawn) */
#endif
			fb = band_buf - s.y0 * STRIDE;	/* (its rows in the band) */
			banding = 1;
			rd_lost = 0;
			repaint_draw(s);
			if (!(fresh & 1) || !rd_lost)
				break;
			fresh = 0;	/* (a piece not drawn, too many: again, from the screen) */
			banding = 0;
			fb = scr_fb;
		}
#if (!defined(MACPLUS) || defined(SE30)) && !defined(NATIVE) && !defined(AMIGA)
		if (pb)
			ptr_band(s);
#endif
		banding = 0;
		fb = scr_fb;
#if defined(COLOR8) && defined(MACPLUS)
		kc_take();
#endif
		band_put(band_buf, s);
	}
#if (!defined(MACPLUS) || defined(SE30)) && !defined(NATIVE) && !defined(AMIGA)
	if (pb) {			/* (on the screen again, as it went: what's under it kept) */
		memcpy(under, pb_under, sizeof(under));
		memcpy(under_m, pb_m, sizeof(under_m));
		ptr_on = 1;
	}
#endif
#if defined(COLOR8) && defined(MACPLUS)
	kc_band = 0;
#endif
	if (!r_empty(rep_after)) {
		r = rep_after;
		rep_after = R(0, 0, 0, 0);
		repaint(r);
	}
}

#if defined(COLOR8) && defined(MACPLUS)
/*
 * A NuBus card's screen (the IIfx's 8*24: 3.8 MB/s written, 2.2 read --
 * fbbench's; a whole screen ~95 ms): what's put there kept in RAM too
 * (vsh), and only what differs from it written. Each row's 64-pixel
 * pieces known (vsh_ok's bits) or not: not, all of it written. Not known:
 * whatever's drawn on the screen itself (ptr_hide_r's, not a band's),
 * where an app draws its own window (a lease: as it starts, ends, and at
 * each band put), all of it after a game's full screen. The kernel's
 * pointer: what's under it kept (not the pointer), it written each time --
 * so the screen is the copy but where it's unknown or under the pointer.
 */
static u8 *vsh;
static u32 *vsh_ok;
static int vsh_on = -1;		/* (-1: not looked yet) */
static pixb *vsh_real;		/* (the screen's: during a game's full screen scr_fb's a copy) */
static int dp_nubus(void);

static int vsh_use(void)
{
	if (vsh_on < 0) {
		const char *e = getenv("NUGDESK_VSH");

		vsh_on = e ? atoi(e) : dp_nubus();
		if (vsh_on && SW <= 32 * 64 && kc) {
			vsh = malloc((size_t)SH * STRIDE * sizeof(pixb));
			vsh_ok = calloc(SH, sizeof(u32));
			vsh_real = scr_fb;
		}
		if (!vsh || !vsh_ok)
			vsh_on = 0;
	}
	return vsh_on && scr_fb == vsh_real && stride == STRIDE;
}

static void vsh_inval(struct rect r)
{
	u32 m;
	int y, c0, c1;

	if (vsh_on <= 0)
		return;
	r = r_and(r, R(0, 0, SW, SH));
	if (r_empty(r))
		return;
	c0 = r.x0 >> 6, c1 = (r.x1 - 1) >> 6;
	m = (c1 >= 31 ? ~0u : (2u << c1) - 1) & ~((1u << c0) - 1);
	for (y = r.y0; y < r.y1; y++)
		vsh_ok[y] &= ~m;
}

static void vsh_leases(void);

/* a row's pixels x0..x1 from src (the band's row, the screen's x): what
 * differs from the copy (all, where it's unknown) to the screen, the copy
 * after; skip: its pixels there not put on the screen (the pointer's) */
static void vsh_row(int y, const u8 *src, int x0, int x1, int kx0, int kx1)
{
	u8 *d = (u8 *)(scr_fb + y * STRIDE), *h = vsh + (size_t)y * STRIDE * sizeof(pixb);
	int c;

	for (c = x0 >> 6; c <= (x1 - 1) >> 6; c++) {
		int a = max(x0, c << 6), e = min(x1, (c << 6) + 64), i = a;
		u32 bit = 1u << c;

		if (!(vsh_ok[y] & bit)) {
			if (kx0 < kx1 && kx0 < e && kx1 > a) {	/* (round the pointer) */
				if (kx0 > a)
					memcpy(d + a, src + a, kx0 - a);
				if (kx1 < e)
					memcpy(d + kx1, src + kx1, e - kx1);
			} else
				memcpy(d + a, src + a, e - a);
		} else {
			for (; i < e && (i & 3); i++)
				if (src[i] != h[i] && (i < kx0 || i >= kx1))
					d[i] = src[i];
			for (; i + 4 <= e; i += 4)
				if (*(const u32 *)(src + i) != *(const u32 *)(h + i)) {
					if (i + 4 <= kx0 || i >= kx1)
						*(u32 *)(d + i) = *(const u32 *)(src + i);
					else {
						int j;

						for (j = i; j < i + 4; j++)
							if (j < kx0 || j >= kx1)
								d[j] = src[j];
					}
				}
			for (; i < e; i++)
				if (src[i] != h[i] && (i < kx0 || i >= kx1))
					d[i] = src[i];
		}
		memcpy(h + a, src + a, e - a);
		if (a == c << 6 && e == min(SW, (c << 6) + 64))
			vsh_ok[y] |= bit;
	}
}

/*
 * A row's pixels x0..x1 read (to dst, its pixel x0's): from the copy where
 * it's known, the screen where not -- the card's memory slow to read (2.2
 * MB/s), RAM's not. Under the kernel's pointer the copy has what's under
 * it, the screen the pointer: either way the callers' kc_in_band puts its
 * save there after, the same.
 */
static void vsh_read(u8 *dst, int y, int x0, int x1)
{
	const u8 *s = (const u8 *)(scr_fb + y * STRIDE), *h = vsh + (size_t)y * STRIDE * sizeof(pixb);
	int c;

	for (c = x0 >> 6; c <= (x1 - 1) >> 6; c++) {
		int a = max(x0, c << 6), e = min(x1, (c << 6) + 64);

		memcpy(dst + (a - x0), (vsh_ok[y] & (1u << c) ? h : s) + a, e - a);
	}
}

/* band_put's, by the copy: the pointer's box left out, then the pointer in
 * the band and its box put as it is */
static void kc_in_band(pixb *band, struct rect r, int out);

static void vsh_put(pixb *band, struct rect r)
{
	struct rect K = R(0, 0, 0, 0);
	int y;

	if (r_empty(r))
		return;
	if (kc_band && kc && kc->drawn && kc->depth == 8)
		K = r_and(r, R(kc->dx, kc->dy, kc->dx + 16, kc->dy + kc->h));
	if (r_empty(K))			/* (r_and's apart: its sides crossed) */
		K = R(0, 0, 0, 0);
	vsh_leases();
	for (y = r.y0; y < r.y1; y++) {
		const u8 *src = (const u8 *)(band + (y - r.y0) * STRIDE);
		int in = y >= K.y0 && y < K.y1;

		vsh_row(y, src, r.x0, r.x1, in ? K.x0 : 0, in ? K.x1 : 0);
	}
	kc_in_band(band, r, 1);
	for (y = K.y0; y < K.y1; y++)
		memcpy((u8 *)(scr_fb + y * STRIDE) + K.x0, (const u8 *)(band + (y - r.y0) * STRIDE) + K.x0,
		       K.x1 - K.x0);
	vsh_leases();
}
#endif

/*
 * Part r of a picture put on the screen: r's bytes only, its edge bytes'
 * pixels in r only. The picture's rows are pstride bytes, its first the
 * screen's row py, its first byte the screen's byte pbx.
 */
static void pic_put(const pixb *pic, int pstride, int pbx, int py, struct rect r)
{
	int y, bx0 = r.x0 >> 3, bx1 = (r.x1 + 7) >> 3;
	u8 m0 = 0xff >> (r.x0 & 7), m1 = r.x1 & 7 ? (u8)(0xff << (8 - (r.x1 & 7))) : 0xff;

	if (r_empty(r))
		return;
#if defined(COLOR8) && defined(MACPLUS)
	if (vsh_use()) {	/* (a window's picture put on the screen itself: by the
				 * copy too -- else what it put, not in the copy) */
		r = r_and(r, R(0, 0, SW, SH));
		for (y = r.y0; y < r.y1; y++)
			vsh_row(y, (const u8 *)(pic + (y - py) * pstride - pbx), r.x0, r.x1, 0, 0);
		return;
	}
#endif
	if (bx1 - bx0 == 1)
		m0 &= m1;
	for (y = r.y0; y < r.y1; y++) {
		pixb *d = scr_fb + y * STRIDE;
		const pixb *b = pic + (y - py) * pstride - pbx;

#ifdef NATIVE		/* (the edge bytes: their pixels in r, as copies) */
		int i;

		for (i = 0; i < 8; i++)
			if (m0 & (0x80 >> i))
				d[bx0].p[i] = b[bx0].p[i];
		if (bx1 - bx0 > 1) {
			if (bx1 - bx0 > 2)
				scr_cpy(d + bx0 + 1, b + bx0 + 1, (bx1 - bx0 - 2) * sizeof(pixb));
			for (i = 0; i < 8; i++)
				if (m1 & (0x80 >> i))
					d[bx1 - 1].p[i] = b[bx1 - 1].p[i];
		}
#else
		d[bx0] = (d[bx0] & ~m0) | (b[bx0] & m0);
		if (bx1 - bx0 > 1) {
			if (bx1 - bx0 > 2)
				memcpy(d + bx0 + 1, b + bx0 + 1, bx1 - bx0 - 2);
			d[bx1 - 1] = (d[bx1 - 1] & ~m1) | (b[bx1 - 1] & m1);
		}
#endif
	}
}

/* rows r.y0.. of a band (laid out as the screen's, from its row r.y0) */
#if defined(COLOR8) && defined(MACPLUS)
/*
 * The kernel's pointer, held and left on the screen while a band's drawn:
 * in: what its save holds put in the band where it is (the band a copy of
 * the screen -- the pointer's pixels in it otherwise); out: what's new
 * under its pixels into its save, they its own again in the band. So it's
 * never taken off the screen to draw under it -- never seen to blink.
 */
static void kc_in_band(pixb *band, struct rect r, int out)
{
	int row, k;

	if (!kc_band || !kc || !kc->drawn || kc->depth != 8)
		return;
	for (row = 0; row < kc->h; row++) {
		int yy = kc->dy + row, lx0 = 0, lx1 = 0;
		unsigned short m = kc->mask[row], ink = kc->ink[row];

		if (yy < r.y0 || yy >= r.y1 || yy < 0 || yy >= SH)
			continue;
		if (kc->lx1 > kc->lx0 && yy >= kc->ly0 && yy < kc->ly1)
			lx0 = kc->lx0, lx1 = kc->lx1;
		for (k = 0; k < 16; k++, m <<= 1, ink <<= 1) {
			int xx = kc->dx + k;
			pix *q;

			if (!(m & 0x8000) || xx < r.x0 || xx >= r.x1 || xx < 0 || xx >= SW ||
			    (xx >= lx0 && xx < lx1))
				continue;
			q = &band[(yy - r.y0) * STRIDE].p[xx];
			if (out) {
				kc->save8[kc->cur][row][k] = *q;
				*q = ink & 0x8000 ? kc->ink8 : kc->paper8;
			} else
				*q = kc->save8[kc->cur][row][k];
		}
	}
}
#endif

static void band_put(const pixb *band, struct rect r)
{
#ifdef SHADOW	/* (the pointer, shown meanwhile, off what's put there first: else
		 * its save is of what was, and taken off later puts that back) */
	ptr_hide_r0(r);
#endif
#if defined(COLOR8) && defined(MACPLUS)
	if (vsh_use()) {		/* (a NuBus card's: only what's changed) */
		vsh_put((pixb *)band, r);
		return;
	}
	kc_in_band((pixb *)band, r, 1);
#endif
#ifdef AMIGA
	if (rom_gfx && band == band_buf) {
		rom_copy(&rom_band, r.x0, 0, &rom_scr, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0);
		return;
	}
#endif
	pic_put(band, STRIDE, 0, r.y0, r);
}

#ifdef COLOR8
/*
 * A window being moved (move_window's): its content, where it was on the
 * screen and showing (mv_v, the old place's terms), copied to where it's
 * going in the band, not drawn again -- what a game does, its pixels
 * moved, the rest only what's uncovered. So a drag goes as fast as the
 * pointer, whatever's in the window.
 */
static struct win *mv_w;
static int mv_dx, mv_dy;
static struct rect mv_v;
static int r_less(struct rect *l, int n, struct rect c);

static void win_piece_draw(struct win *w, struct rect a, int lay)
{
	if (lay) {
		clip = a;
		w->ops->draw(w, a);
	} else
		draw_win_part(w, a);
}

static void win_piece(struct win *w, struct rect a, int lay)
{
	struct rect C, l[MAXR];
	int y, n, k;

	if (w != mv_w || fb == scr_fb ||
	    r_empty(C = r_and(a, R(mv_v.x0 + mv_dx, mv_v.y0 + mv_dy, mv_v.x1 + mv_dx, mv_v.y1 + mv_dy)))) {
		win_piece_draw(w, a, lay);
		return;
	}
	for (y = C.y0; y < C.y1; y++)
#if defined(COLOR8) && defined(MACPLUS)
		if (vsh_use())		/* (where it was: by the copy, a NuBus card's) */
			vsh_read(&fb[y * stride].p[C.x0], y - mv_dy, C.x0 - mv_dx, C.x1 - mv_dx);
		else
#endif
		memcpy(&fb[y * stride].p[C.x0], &scr_fb[(y - mv_dy) * STRIDE].p[C.x0 - mv_dx], C.x1 - C.x0);
#ifdef MACPLUS
	if (kc && kc->drawn && kc->depth == 8) {	/* (the kernel's pointer, on the
							 * screen there: what's under it) */
		int row, i;

		for (row = 0; row < kc->h; row++) {
			int sy = kc->dy + row, dy = sy + mv_dy;
			unsigned short m = kc->mask[row];

			if (dy < C.y0 || dy >= C.y1)
				continue;
			for (i = 0; i < 16; i++, m <<= 1) {
				int dx = kc->dx + i + mv_dx;

				if ((m & 0x8000) && dx >= C.x0 && dx < C.x1)
					fb[dy * stride].p[dx] = kc->save8[kc->cur][row][i];
			}
		}
	}
#endif
	l[0] = a;
	n = r_less(l, 1, C);
	for (k = 0; k < n; k++)
		win_piece_draw(w, l[k], lay);
}
#endif

static void repaint_draw(struct rect r)
{
	struct rect left[MAXR], next[MAXR], old = clip;
	int n = 1, m, i, j;

	r = r_and(r, R(0, 0, SW, SH));
	if (r_empty(r))
		return;
	if (open_menu >= 0 || VOL_UP) {
		if (r_empty(rep_pend))
			rep_pend = r;
		else
			rep_pend = R(min(rep_pend.x0, r.x0), min(rep_pend.y0, r.y0),
				     max(rep_pend.x1, r.x1), max(rep_pend.y1, r.y1));
		return;
	}
	ptr_hide_r(r);
	left[0] = r;
	for (i = nwins - 1; i >= 0 && n; i--) {
		struct win *w = wins[i];
		/* (see-through frames: each window's content only, this layer;
		 * the frames after, over it) */
		int lay = TB_LAYER && !(w->flags & WF_PLAIN);
		struct rect o = lay ? w_content(w) : w_outer(w);

		if (w->tile)
			continue;
		for (j = m = 0; j < n; j++) {
			struct rect L = left[j], a = r_and(L, o);
			int y0, y1;

			if (r_empty(a)) {
				next[m++] = L;
				continue;
			}
			if (m + 4 > MAXR) {
				rd_lost = 1;
				break;
			}
			if (desk_only)
				;
#ifdef COLOR8
			else
				win_piece(w, a, lay);
#else
			else if (lay) {
				clip = a;
				w->ops->draw(w, a);
			} else
				draw_win_part(w, a);
#endif
			y0 = max(L.y0, o.y0);
			y1 = min(L.y1, o.y1);
			if (L.y0 < o.y0)
				next[m++] = R(L.x0, L.y0, L.x1, o.y0);
			if (L.y1 > o.y1)
				next[m++] = R(L.x0, o.y1, L.x1, L.y1);
			if (L.x0 < o.x0)
				next[m++] = R(L.x0, y0, o.x0, y1);
			if (L.x1 > o.x1)
				next[m++] = R(o.x1, y0, L.x1, y1);
		}
		memcpy(left, next, m * sizeof(left[0]));
		n = m;
	}
	for (j = 0; j < n; j++) {
		clip = left[j];
		if (clip.y1 > MBH)
			draw_desktop();
		if (clip.y0 < MBH)
			draw_menubar();
	}
	if (TB_LAYER)
		frames_over(r);
#ifdef COLOR8
	if (DOCK_SHOWN)
		dock_draw(r);
#endif
	clip = old;
}

/* (rects l[0..n) less c: the pieces, at most MAXR; the new count) */
static int r_less(struct rect *l, int n, struct rect c)
{
	struct rect t[MAXR];
	int j, m = 0;

	for (j = 0; j < n; j++) {
		struct rect L = l[j], a = r_and(L, c);

		if (r_empty(a)) {
			if (m < MAXR)
				t[m++] = L;
			continue;
		}
		if (m + 4 > MAXR)
			break;
		if (L.y0 < a.y0)
			t[m++] = R(L.x0, L.y0, L.x1, a.y0);
		if (L.y1 > a.y1)
			t[m++] = R(L.x0, a.y1, L.x1, L.y1);
		if (L.x0 < a.x0)
			t[m++] = R(L.x0, a.y0, a.x0, a.y1);
		if (L.x1 > a.x1)
			t[m++] = R(a.x1, a.y0, L.x1, a.y1);
	}
	memcpy(l, t, m * sizeof(t[0]));
	return m;
}

/*
 * The second layer, see-through frames' (Cope-ium's): each window's frame
 * in r, from the back window to the front, over what's drawn there already
 * (the contents, the desktop, the frames behind) -- but where a content in
 * front covers it
 */
static void frames_over(struct rect r)
{
	struct rect l[MAXR];
	int i, j, k, n;

	for (i = 0; i < nwins; i++) {
		struct win *w = wins[i];

		if (w->tile || (w->flags & WF_PLAIN))
			continue;
		l[0] = r_and(r, w_outer(w));
		n = !r_empty(l[0]);
		if (n)
			n = r_less(l, n, w_content(w));
		for (j = i + 1; j < nwins && n; j++)
			if (!wins[j]->tile)
				n = r_less(l, n, (wins[j]->flags & WF_PLAIN) ? w_outer(wins[j]) : w_content(wins[j]));
		for (k = 0; k < n; k++) {
			clip = l[k];
			draw_frame(w);
		}
	}
}

/* the title bar (an activation changes it) */
static struct rect w_title(struct win *w)
{
	if (w->flags & WF_PLAIN)
		return R(0, 0, 0, 0);
	return R(w->x - 1 - FR_L, w->y - TOP, w->x + w->w + 1 + FR_R, w->y);
}

/* where a new window goes: as nanowm's, a step down and right from the
 * last, its content's left on a byte (copies and text are whole bytes) */
static void place(struct win *w)
{
	static int lastx, lasty;
	int width = w->w + 2, height = w->h + TOP + grow_h(w) + 1, x, y;

	x = lastx + 20;
	if (x + width > SW)
		x = 0;
	lastx = x;
	y = lasty + 20;
	if (y + height > SH)
		y = 0;
	if (y < MBH + 6)		/* (a little below the menu bar, not against it) */
		y = MBH + 6;
	lasty = y;
	w->x = ((x + 1 + 4) & ~7);
	w->y = y + TOP;
}

/* centered, as the desktop's dialogs */
static void center(struct win *w)
{
	/* (in the screen below the menu bar: its frame, title bar and all) */
	int outer = TOP + w->h + 1;

	w->x = ((SW - w->w - 2) / 2 + 1 + 4) & ~7;
	w->y = MBH + (SH - MBH - outer) / 2 + TOP;
	if (w->y < MBH + TOP)
		w->y = MBH + TOP;
}

/* (a test script that starts "cascade": windows placed as before they were
 * centered -- its clicks in them were written for that) */
static int cascade_windows;

/* an app's window, new: centered (not on top of one there already: down
 * and right of it) */
static void center_new(struct win *w)
{
	int i, moved = 1, n = 0;

	if (cascade_windows) {
		place(w);
		return;
	}
	center(w);
	while (moved && n++ < 8) {
		moved = 0;
		for (i = 0; i < nwins; i++)
			if (wins[i]->x == w->x && wins[i]->y == w->y && !wins[i]->tile) {
				w->x += 16;
				w->y += 16;
				moved = 1;
			}
	}
	if (w->y + w->h + grow_h(w) > SH)
		w->y = MBH + TOP;
}

static void win_add(struct win *w)
{
	struct win *was = front();

	if (nwins == MAXWIN) {
		if (w->ops->close)
			w->ops->close(w);
		free(w);
		return;
	}
	if (!w->minw)
		w->minw = 80, w->minh = 40;
	wins[nwins++] = w;
	if (was)
		repaint(w_title(was));
	repaint(w_outer(w));
}

static int win_index(struct win *w)
{
	int i;

	for (i = 0; i < nwins && wins[i] != w; i++)
		;
	return i;
}

static void win_raise(struct win *w)
{
	struct win *was = front();
	int i = win_index(w);

	if (w == was || i == nwins)
		return;
	/* (only what was covered drawn, and its title: the rest's on the screen
	 * already -- all of it drawn, an app's window that draws itself was
	 * white till it had, a flash at each click from one side of the split
	 * screen to the other) */
	{
		struct rect o = w_outer(w);
		int j;

		memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
		wins[nwins - 1] = w;
		for (j = i;	/* (those that were in front of it) */ j < nwins - 1; j++) {
			struct rect c = r_and(o, w_outer(wins[j]));

			if (!wins[j]->tile && !r_empty(c))
				repaint(c);
		}
		repaint(w_title(w));
	}
	if (was)
		repaint(w_title(was));
}

static void close_gaps(void);

/* a window gone, nothing drawn (the caller draws what it uncovered) */
static void win_remove(struct win *w)
{
	int i = win_index(w);

	if (i == nwins)
		return;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	nwins--;
	if (w->ops->close)
		w->ops->close(w);
	free(w);
}

static void win_close(struct win *w)
{
	struct rect r = w->tile ? tile_rect(w->tile - 1) : w_outer(w);
	int i = win_index(w);

	if (i == nwins)
		return;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	nwins--;
	if (w->ops->close)
		w->ops->close(w);
	if (w->tile)
		close_gaps();
	repaint(r);
	if (front())
		repaint(w_title(front()));
	free(w);
}

static int tile_rows(struct win *rows[NROWS][TROW], int cnt[NROWS]);

/* the rows there's room for: up to the menu bar (8 on a 640 x 480 screen,
 * 5 on the Plus's) */
static int tile_maxrows(void)
{
	return min(NROWS, (SH - MBH - TILE_GAP) / (TILE + TILE_GAP));
}

/* minimized: a tile at the end of the lowest row with room (a row of its
 * own above them all, if they're full) */
static void minimize(struct win *w)
{
	struct win *rows[NROWS][TROW];
	int cnt[NROWS], nrows, i;
	struct rect r = w_outer(w);

	if (w->flags & (WF_NOMOVE | WF_MODAL))
		return;
	nrows = tile_rows(rows, cnt);
	for (i = 0; i < nrows && cnt[i] == TROW; i++)
		;
	if (i >= tile_maxrows())
		return;
	i = i * TROW + (i < nrows ? cnt[i] : 0);
#ifdef COLOR8
	if (DOCK_SHOWN) {	/* (into the Dock: its picture first, as it shows) */
		struct rect to;

		thumb_take(w);
		w->tile = i + 1;	/* (its place there, laid out with it) */
		dk_layout(dk_mx);
		to = dk_win_rect(w);
		w->tile = 0;
		dk_zoom(r, to, 20);
		w->tile = i + 1;
		repaint(r);
		dock_refresh();
		if (front())
			repaint(w_title(front()));
		return;
	}
#endif
	w->tile = i + 1;
	/* (behind the others: the desktop's) */
	repaint(r);
	repaint(tile_rect(i));
	if (front())
		repaint(w_title(front()));
}

#ifdef FINDER	/* (the shell disk: no room) */
static void outline(int x, int y, int w, int h);

/*
 * A tile dragged: its outline follows the pointer; let go, it takes the
 * place nearest, the others moving along (still with no gaps).
 */
static void tile_moved(void)
{
	struct rect t = tile_rect(tile_held - 1);

	if (!tile_drag) {
		if (abs(mx - tile_px) < 4 && abs(my - tile_py) < 4)
			return;
		tile_drag = 1;
	} else
		outline(tile_lx, tile_ly, TILE, TILE);		/* (erased) */
	tile_lx = t.x0 + mx - tile_px;
	tile_ly = max(MBH, t.y0 + my - tile_py);
	outline(tile_lx, tile_ly, TILE, TILE);
}

static void tiles_place(struct win *rows[NROWS][TROW], int cnt[NROWS]);

/* let go: the row it's over (one of a new row's above the top one), and
 * the place in it between the tiles it's dropped between */
static void tile_drop(void)
{
	struct win *rows[NROWS][TROW], *w = NULL;
	int cnt[NROWS], nrows, i, k, fr = 0, tr, at, cx, cy;

	outline(tile_lx, tile_ly, TILE, TILE);
	nrows = tile_rows(rows, cnt);
	for (i = 0; i < nrows && !w; i++)
		for (k = 0; k < cnt[i]; k++)
			if (rows[i][k]->tile == tile_held) {
				w = rows[i][k];
				fr = i;
				memmove(rows[i] + k, rows[i] + k + 1, (cnt[i] - k - 1) * sizeof(w));
				cnt[i]--;
				break;
			}
	tile_held = 0;
	if (!w)
		return;
	cx = tile_lx + TILE / 2;
	cy = tile_ly + TILE / 2;
	tr = cy >= SH ? 0 : (SH - cy) / (TILE + TILE_GAP);
	if (tr > nrows)
		tr = nrows;
	/* (no room there -- a full row, or no more rows: back where it was) */
	if (tr >= tile_maxrows() || (tr < nrows && cnt[tr] == TROW && tr != fr)) {
		repaint(tile_rect(w->tile - 1));
		return;
	}
	if (tr == nrows) {			/* a new row, above */
		cnt[tr] = 0;
		at = 0;
	} else
		for (at = 0; at < cnt[tr] && tile_rect(rows[tr][at]->tile - 1).x0 + TILE / 2 < cx; at++)
			;
	memmove(rows[tr] + at + 1, rows[tr] + at, (cnt[tr] - at) * sizeof(w));
	rows[tr][at] = w;
	cnt[tr]++;
	w->tile = -w->tile;	/* (moved, whatever its place: drawn again in tiles_place) */
	tiles_place(rows, cnt);
}
#endif

static void repaint_minus(struct rect r, struct rect n);
static struct rect gaps_skip;		/* (drawn already: not again -- a window
					 * just restored over the tiles) */

/* the tiles in their rows, each row left to right (cnt: how many in each;
 * the rows above the last with any: none) */
static int tile_rows(struct win *rows[NROWS][TROW], int cnt[NROWS])
{
	int i, k, n = 0;

	for (i = 0; i < NROWS; i++)
		cnt[i] = 0;
	for (k = 0; k < NSLOTS; k++)
		for (i = 0; i < nwins; i++)
			if (wins[i]->tile == k + 1) {
				int r = k / TROW;

				rows[r][cnt[r]++] = wins[i];
				if (r + 1 > n)
					n = r + 1;
			}
	return n;
}

/* the tiles put in their places: each row from the left, no row empty
 * below one that isn't; each that moved drawn where it was and is (a tile
 * moved marked by its place negated) */
static void tiles_place(struct win *rows[NROWS][TROW], int cnt[NROWS])
{
	struct rect was[NSLOTS], now[NSLOTS];
	int i, k, r = 0, n = 0;

	for (i = 0; i < NROWS; i++) {
		if (!cnt[i])
			continue;
		for (k = 0; k < cnt[i]; k++) {
			struct win *w = rows[i][k];
			int old = w->tile < 0 ? -w->tile : w->tile, moved = w->tile < 0;

			w->tile = r * TROW + k + 1;
			if (moved || old != w->tile) {
				was[n] = tile_rect(old - 1);
				now[n++] = tile_rect(w->tile - 1);
			}
		}
		r++;
	}
	/* (drawn once all are in their places: none drawn where another was) */
	for (i = 0; i < n; i++) {
		repaint_minus(was[i], gaps_skip);
		repaint_minus(now[i], gaps_skip);
	}
}

/* the tiles after a gap move along into it (a row emptied: the rows above
 * move down) */
static void close_gaps(void)
{
	struct win *rows[NROWS][TROW];
	int cnt[NROWS];

	tile_rows(rows, cnt);
	tiles_place(rows, cnt);
}

static void restore_tile(struct win *w)
{
	struct rect t = tile_rect(w->tile - 1);
	int i = win_index(w);

#ifdef COLOR8
	if (DOCK_SHOWN) {	/* (out of the Dock: from its place there) */
		dk_layout(dk_mx);
		dk_zoom(dk_win_rect(w), w_outer(w), 10);	/* (out of the Dock: twice as fast) */
	}
#endif
	w->tile = 0;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	wins[nwins - 1] = w;
	/* (the window first, whole, then the tiles' places it doesn't cover:
	 * its tile's place first, drawn there before the rest of it, showed a
	 * piece of it where the tile had been) */
	repaint(w_outer(w));
	repaint_minus(t, w_outer(w));
	gaps_skip = w_outer(w);
	close_gaps();
	gaps_skip = R(0, 0, 0, 0);
	for (i = 0; i < nwins - 1; i++)
		if (!wins[i]->tile)
			repaint(w_title(wins[i]));
#ifdef COLOR8
	if (DOCK_SHOWN)
		dock_refresh();
#endif
}

/* r, less what's in n: drawn again (up to four pieces) */
static void repaint_minus(struct rect r, struct rect n)
{
	struct rect a = r_and(r, n);

	if (r_empty(a)) {
		repaint(r);
		return;
	}
	if (r.y0 < a.y0)
		repaint(R(r.x0, r.y0, r.x1, a.y0));
	if (a.y1 < r.y1)
		repaint(R(r.x0, a.y1, r.x1, r.y1));
	if (r.x0 < a.x0)
		repaint(R(r.x0, a.y0, a.x0, a.y1));
	if (a.x1 < r.x1)
		repaint(R(a.x1, a.y0, r.x1, a.y1));
}

static int w_clear(struct win *w);

/*
 * A window to x, y (its content's corner; x on a byte, as it was). In
 * front and showing whole, before and after, its pixels are copied there
 * (whole bytes: x moves by 8s) and only what it uncovered is drawn again,
 * and the bits of bytes beside it the copy brought along. Drawing all of
 * it again took the Lisa a long time.
 */
static int glass_win(struct win *w);
static int nt_max_rows(void);
static int nt_max_cols(void);

static void move_window(struct win *w, int x, int y)
{
	struct rect was = w_outer(w), now;
	int dx = x - w->x, dy = y - w->y, row, b0, b1, ok_;

#ifdef COLOR8
	if (!NO_BANDS) {	/* (all of it, before and after, in one band: its
				 * content copied, win_piece's -- if it's in front,
				 * its own pixels on the screen, not under the Dock) */
		struct rect c = w_content(w);

		if (w == front() && !glass_win(w)) {
			mv_v = r_and(c, R(0, MBH, SW, SH));
			if (DOCK_SHOWN)
				mv_v.y1 = min(mv_v.y1, dock_reach().y0);
			mv_w = w, mv_dx = dx, mv_dy = dy;
		}
		w->x = x;
		w->y = y;
		now = w_outer(w);
		repaint(R(min(was.x0, now.x0), min(was.y0, now.y0), max(was.x1, now.x1), max(was.y1, now.y1)));
		mv_w = NULL;
		return;
	}
#endif
	ok_ = w == front() && w_clear(w) && was.x0 >= 0 && was.x1 <= SW && was.y0 >= MBH &&
	      was.y1 <= SH && !(dx & 7) && !glass_win(w) && !TB_LAYER;
	w->x = x;
	w->y = y;
	now = w_outer(w);
	/* (moved down past the screen's bottom: the rows that land on it) */
	if (!ok_ || now.x0 < 0 || now.x1 > SW || now.y0 < MBH) {
		/* (the window once, then what it uncovered: each drawn once) */
		repaint(now);
		repaint_minus(was, now);
		return;
	}
	ptr_hide_r(R(min(was.x0, now.x0), min(was.y0, now.y0), max(was.x1, now.x1),
		     min(SH, max(was.y1, now.y1))));
#ifdef AMIGA
	if (rom_gfx) {			/* (to the pixel: nothing beside it comes too) */
		rom_copy(&rom_scr, was.x0, was.y0, &rom_scr, now.x0, now.y0, was.x1 - was.x0,
			 min(was.y1, SH - max(dy, 0)) - was.y0);
		repaint_minus(was, now);
		return;
	}
#endif
	b0 = was.x0 >> 3;
	b1 = (was.x1 + 7) >> 3;
	if (dy > 0) {
		for (row = min(was.y1, SH - dy) - 1; row >= was.y0; row--)
			memmove(fb + (row + dy) * STRIDE + b0 + dx / 8, fb + row * STRIDE + b0, (b1 - b0) * sizeof(pixb));
	} else
		for (row = was.y0; row < was.y1; row++)
			memmove(fb + (row + dy) * STRIDE + b0 + dx / 8, fb + row * STRIDE + b0, (b1 - b0) * sizeof(pixb));
	repaint_minus(was, now);
	/* (the bytes either side: what was beside it came too) */
	repaint(R(now.x0 & ~7, now.y0, now.x0, now.y1));
	repaint(R(now.x1, now.y0, (now.x1 + 7) & ~7, now.y1));
}

/* a menu open, or an outline up: drawing waits */
static struct win *dragging, *sizing;

static int quiet(void)
{
	return open_menu >= 0 || VOL_UP || dragging || sizing;
}

/* a window's content again (an app's, as it changes) */
static void win_redraw(struct win *w)
{
	if (quiet())
		return;
	if (w->tile) {
		if (w->flags & WF_LIVE)
			repaint(tile_rect(w->tile - 1));
		return;
	}
	repaint(w_content(w));
}

/* part of a window drawn again: r in its content's terms */
static void win_redraw_r(struct win *w, struct rect r)
{
	if (quiet() || w->tile)
		return;
	repaint(r_and(R(w->x + r.x0, w->y + r.y0, w->x + r.x1, w->y + r.y1), w_content(w)));
}

/*
 * A live window's (or tile's) picture, as it changes (NugMon's, Eyes'):
 * drawn straight over what's there, only the parts that change, when
 * nothing's in front of it (live_update tells its drawing so); else
 * through repaint. Each change was the desktop under it, the window's
 * white, then its picture: on the Lisa, all of them seen in turn.
 */
static int live_update;

static int tile_clear(struct win *w)
{
	struct rect t = tile_rect(w->tile - 1);
	int i;

	for (i = 0; i < nwins; i++)
		if (!wins[i]->tile && !r_empty(r_and(t, w_outer(wins[i]))))
			return 0;
	return 1;
}

static int w_clear(struct win *w);

/* a live tile's change, a window partly over it: only the parts that show,
 * each clipped (through repaint, the desktop's gray came first, over the
 * window too, for a moment) -- r less the windows from i on */
static void tile_pieces(struct win *w, struct rect r, int i)
{
	struct rect o, t = tile_rect(w->tile - 1), old = clip;

	for (; i < nwins; i++) {
		if (wins[i]->tile)
			continue;
		o = w_outer(wins[i]);
		if (r_empty(r_and(r, o)))
			continue;
		/* (above, below, left, right of it: what's left of r) */
		if (o.y0 > r.y0)
			tile_pieces(w, R(r.x0, r.y0, r.x1, o.y0), i + 1);
		if (o.y1 < r.y1)
			tile_pieces(w, R(r.x0, o.y1, r.x1, r.y1), i + 1);
		if (o.x0 > r.x0)
			tile_pieces(w, R(r.x0, max(r.y0, o.y0), o.x0, min(r.y1, o.y1)), i + 1);
		if (o.x1 < r.x1)
			tile_pieces(w, R(o.x1, max(r.y0, o.y0), r.x1, min(r.y1, o.y1)), i + 1);
		return;
	}
	ptr_hide_r(r);
	clip = r;
	live_update = 1;
	w->ops->tile(w, t.x0, t.y0);
	live_update = 0;
	clip = old;
}

/* a live window's change, others partly over it: only the parts that show
 * (through repaint, the windows over it were drawn again too -- an app's,
 * with no picture kept here, white and then its own drawing, each time
 * NugMon looked) -- r less the windows from i on (those in front of it) */
static void win_pieces(struct win *w, struct rect r, int i)
{
	struct rect o, old = clip;

	for (; i < nwins; i++) {
		if (wins[i]->tile)
			continue;
		o = w_outer(wins[i]);
		if (r_empty(r_and(r, o)))
			continue;
		if (o.y0 > r.y0)
			win_pieces(w, R(r.x0, r.y0, r.x1, o.y0), i + 1);
		if (o.y1 < r.y1)
			win_pieces(w, R(r.x0, o.y1, r.x1, r.y1), i + 1);
		if (o.x0 > r.x0)
			win_pieces(w, R(r.x0, max(r.y0, o.y0), o.x0, min(r.y1, o.y1)), i + 1);
		if (o.x1 < r.x1)
			win_pieces(w, R(o.x1, max(r.y0, o.y0), r.x1, min(r.y1, o.y1)), i + 1);
		return;
	}
	if (r_empty(r))
		return;
	ptr_hide_r(r);
	clip = r;
	live_update = 1;
	w->ops->draw(w, r);
	live_update = 0;
	clip = old;
}

static void live_redraw(struct win *w)
{
	struct rect r, old = clip;

	if (quiet())
		return;
	if (w->tile && DOCK_SHOWN)	/* (the Dock's picture: still) */
		return;
	if (w->tile && (w->flags & WF_LIVE) && w->ops->tile && !tile_clear(w)) {
		tile_pieces(w, tile_rect(w->tile - 1), 0);
		return;
	}
	if (!w->tile && !w_clear(w)) {	/* (the parts that show: not the windows
					 * over it drawn again) */
		int i;

		for (i = 0; i < nwins && wins[i] != w; i++)
			;
		if (i < nwins) {
			struct rect c = w_content(w);

			if (c.x0 < 0)
				c.x0 = 0;
			if (c.y0 < MBH)
				c.y0 = MBH;
			if (c.x1 > SW)
				c.x1 = SW;
			if (c.y1 > SH)
				c.y1 = SH;
			win_pieces(w, c, i + 1);
			return;
		}
	}
	if (w->tile ? !(w->flags & WF_LIVE) || !tile_clear(w) : !w_clear(w)) {
		win_redraw(w);
		return;
	}
	r = w->tile ? tile_rect(w->tile - 1) : w_content(w);
	ptr_hide_r(r);
	clip = r;
	live_update = 1;
	if (w->tile)
		w->ops->tile(w, r.x0, r.y0);
	else
		w->ops->draw(w, r);
	live_update = 0;
	clip = old;
}

static struct win *new_win(int w, int h, const char *title, const struct win_ops *ops)
{
	struct win *n = calloc(1, sizeof(*n));

	if (!n)
		return NULL;
	n->w = w;
	n->h = h;
	strncpy(n->title, title, sizeof(n->title) - 1);
	n->ops = ops;
	n->icon = app_icon(title);
	if (n->icon < 0)
		n->icon = I_COUNT + WMI_GENERIC;
	return n;
}

static void plain_close(struct win *w)
{
	free(w->data);
}

/* ---- the outline: dragging and sizing, as the Mac's ---- */

/*
 * A 1-pixel rectangle inverted through the desktop's gray: solid over the
 * desktop, dotted over a window. Drawn twice, it's gone.
 */
static void outline(int x, int y, int w, int h)
{
	int i;

	if (w <= 0 || h <= 0)
		return;
	/* (drawn twice, it's gone: so in the list once, or not at all) */
	for (i = 0; i < noutl; i++)
		if (outl[i].x0 == x && outl[i].y0 == y && outl[i].x1 == x + w && outl[i].y1 == y + h)
			break;
	if (i < noutl)
		outl[i] = outl[--noutl];
	else if (noutl < 4)
		outl[noutl++] = R(x, y, x + w, y + h);
	outline_xor(x, y, w, h);
}

static void outline_xor(int x, int y, int w, int h)
{
	int x2 = x + w - 1, y2 = y + h - 1, yy;
	struct rect old = clip;

	if (w <= 0 || h <= 0)
		return;
#ifdef NATIVE
	/* (a solid line, the colors under it inverted; its four sides alone
	 * changed -- not all inside it, for the screen to look at again) */
#ifdef COLOR8	/* (the kernel's pointer off it first: else it's put back over
		 * the line, a piece of it left) */
	ptr_hide_r(R(x, y, x + w, y + h));
#else
	scr_touch(R(x, y, x + w, y + h));
#endif
	clip = R(0, 0, SW, SH);
#ifdef COLOR8
	nx_xor = C_GRAY;	/* (the gray black, white and black gray: seen on
				 * all three -- XOR 0xFF made the gray a gray) */
#else
	nx_xor = 0x8880;	/* (each color's top bit: gray to near black, white
				 * to gray -- seen on both; the whole of C_XOR
				 * made the desktop's gray another such gray) */
#endif
	fill(x, y, x + w, y + 1, INVERT);
	if (h > 1)
		fill(x, y2, x + w, y2 + 1, INVERT);
	fill(x, y + 1, x + 1, y2, INVERT);
	if (w > 1)
		fill(x2, y + 1, x2 + 1, y2, INVERT);
#ifdef SHADOW
	nx_dirty(R(x, y, x + w, y + 1));
	nx_dirty(R(x, y2, x + w, y2 + 1));
	nx_dirty(R(x, y, x + 1, y2 + 1));
	nx_dirty(R(x2, y, x2 + 1, y2 + 1));
#endif
	nx_xor = C_XOR;
	clip = old;
#else
	ptr_hide_r(R(x, y, x + w, y + h));
	clip = R(0, 0, SW, SH);
	for (yy = max(y, 0); yy <= y2 && yy < SH; yy++) {
		u8 pat = (yy & 1) ? 0x55 : 0xAA;

		if (yy == y || yy == y2) {
			int xx;

			for (xx = max(x, 0); xx <= x2 && xx < SW; xx++)
				if (pat & (0x80 >> (xx & 7)))
					fb[yy * STRIDE + (xx >> 3)] ^= 0x80 >> (xx & 7);
		} else {
			if (x >= 0 && x < SW)
				fb[yy * STRIDE + (x >> 3)] ^= pat & (0x80 >> (x & 7));
			if (x2 != x && x2 >= 0 && x2 < SW)
				fb[yy * STRIDE + (x2 >> 3)] ^= pat & (0x80 >> (x2 & 7));
		}
	}
	clip = old;
#endif
}

/* ---- the Wait box (the Lisa's): a black triangle, point down ---- */

#define WAIT_W	300
#define WAIT_H	72

static void wait_box(const char *msg)
{
	int bx = (SW - WAIT_W) / 2, by = (SH - WAIT_H) / 2, y, tw = 60, th = 50;
	int tx = bx + 16, ty = by + (WAIT_H - th) / 2;
	struct rect old = clip;

	ptr_hide();
	clip = R(0, 0, SW, SH);
	fill(bx, by, bx + WAIT_W, by + WAIT_H, WHITE);
	rect(bx, by, WAIT_W, WAIT_H, BLACK);
	rect(bx + 3, by + 3, WAIT_W - 6, WAIT_H - 6, BLACK);
	rect(bx + 4, by + 4, WAIT_W - 8, WAIT_H - 8, BLACK);
	for (y = 0; y < th; y++) {
		int half = (tw / 2) * (th - 1 - y) / (th - 1);

		fill(tx + tw / 2 - half, ty + y, min(tx + tw / 2 + half + 1, tx + tw), ty + y + 1, BLACK);
	}
	text(tx + (tw - str_w("Wait")) / 2, ty + 3, "Wait", WHITE);
	text(tx + tw + 20, by + (WAIT_H - font_h) / 2, msg, BLACK);
	clip = old;
}

/* ---- alerts: a message, and a button or two ---- */

#define BW	76
#define BH	20
#define ALERT_LINES	5

struct alert {
	char msg[ALERT_LINES][48];
	int lines;
	const char *b0, *b1;	/* b1: the action (the default), b0 Cancel */
	int held;		/* the button held down + 1 */
	int bw;			/* its buttons' width: BW, or the longer label's */
	void (*done)(int yes);
};

static int alert_bx(struct win *w, int i)
{
	int bw = ((struct alert *)w->data)->bw;

	return w->x + (i == 0 ? w->w - 16 - bw : w->w - 16 - 2 * bw - 12);
}

static void alert_draw(struct win *w, struct rect r)
{
	struct alert *a = w->data;
	int i, nb = a->b1 ? 2 : 1, by = w->y + w->h - 30;

	fill(r.x0, r.y0, r.x1, r.y1, FACE);
#ifdef COLOR8
	bevel(w->x, w->y, w->x + w->w, w->y + w->h, 0);
#endif
	for (i = 0; i < a->lines; i++)
		text(w->x + 16, w->y + 14 + i * (font_h + 2), a->msg[i], BLACK);
	for (i = 0; i < nb; i++) {
		const char *t = i ? a->b0 : (a->b1 ? a->b1 : a->b0);
		int bx = alert_bx(w, i), bw = a->bw;

#ifdef COLOR8
		button8(bx, by, bw, BH, t, i == 0, a->held == i + 1, 1);
		continue;
#endif
		rect(bx, by, bw, BH, BLACK);
		if (i == 0)
			rect(bx - 2, by - 2, bw + 4, BH + 4, BLACK);
		text(bx + (bw - str_w(t)) / 2, by + (BH - font_h) / 2, t, BLACK);
		if (a->held == i + 1)
			fill(bx, by, bx + bw, by + BH, INVERT);
	}
}

static int alert_hit(struct win *w, int x, int y)
{
	struct alert *a = w->data;
	int i, nb = a->b1 ? 2 : 1, by = w->h - 30;

	for (i = 0; i < nb; i++) {
		int bx = alert_bx(w, i) - w->x;

		if (x >= bx && x < bx + a->bw && y >= by && y < by + BH)
			return i + 1;
	}
	return 0;
}

static void alert_finish(struct win *w, int chosen)
{
	struct alert *a = w->data;
	void (*done)(int) = a->done;
	int yes = a->b1 && chosen == 0;

	win_close(w);
	if (done)
		done(yes);
}

static void alert_click(struct win *w, int x, int y, int dbl)
{
	struct alert *a = w->data;

	a->held = alert_hit(w, x, y);
	if (a->held)		/* (the button only) */
		win_redraw_r(w, R(alert_bx(w, a->held - 1) - w->x - 4, w->h - 34,
				  alert_bx(w, a->held - 1) - w->x + a->bw + 4, w->h - 26 + BH));
}

static void alert_up(struct win *w, int x, int y)
{
	struct alert *a = w->data;
	int h = a->held;

	if (!h)
		return;
	a->held = 0;
	if (alert_hit(w, x - w->x, y - w->y) == h)
		alert_finish(w, h - 1);
	else
		win_redraw_r(w, R(alert_bx(w, h - 1) - w->x - 4, w->h - 34,
				  alert_bx(w, h - 1) - w->x + a->bw + 4, w->h - 26 + BH));
}

static void alert_key(struct win *w, const char *s, int n)
{
	struct alert *a = w->data;

	if (n == 1 && (s[0] == '\r' || s[0] == '\n'))
		alert_finish(w, 0);
	else if (n == 1 && s[0] == 033)
		alert_finish(w, a->b1 ? 1 : 0);
}

static void alert_close(struct win *w)
{
	free(w->data);
}

static const struct win_ops alert_ops = { alert_draw, alert_key, alert_close, alert_click,
					  NULL, NULL, alert_up };

/* msg: lines at '\n'; b1 NULL: only b0 (OK) */
static void alert(const char *msg, const char *b0, const char *b1, void (*done)(int yes))
{
	struct alert *a = calloc(1, sizeof(*a));
	struct win *w;
	int W = 360, H = 110, i;

	if (!a)
		return;
	while (*msg && a->lines < ALERT_LINES) {
		int n = strcspn(msg, "\n");

		if (n > 47) {		/* (too long: at the last space that fits) */
			n = 47;
			while (n > 20 && msg[n] != ' ')
				n--;
			if (msg[n] != ' ')
				n = 47;
		}
		memcpy(a->msg[a->lines], msg, n);
		if (msg[n] == ' ')
			n++;
		if (str_w(a->msg[a->lines]) + 32 > W)
			W = str_w(a->msg[a->lines]) + 32;
		a->lines++;
		msg += n;
		if (*msg == '\n')
			msg++;
	}
	if (W > SW - 12)
		W = SW - 12;
	i = 14 + a->lines * (font_h + 2) + 46;
	if (i > H)
		H = i;
	a->b0 = b0;
	a->b1 = b1;
	a->done = done;
	a->bw = max(BW, max(str_w(b0), b1 ? str_w(b1) : 0) + 20);	/* ("Empty Trash": wider) */
	W = max(W, 2 * a->bw + 44);
	w = new_win(W, H, "", &alert_ops);
	if (!w) {
		free(a);
		return;
	}
	w->data = a;
	w->flags = WF_NOMOVE | WF_MODAL;
	center(w);
	win_add(w);
}

/* ---- NugTerm: the shell on a pty, a few VT100 codes ---- */

/*
 * What's scrolled off the top is kept (8 KB a window, some 300 lines) and
 * shown again with the scroll bar at the right. With a menu bar (NT_MORE:
 * not the single disk's) also: a selection (drag, or a double click for a
 * word) to copy, Select All, Save Text As (with NugEdit's dialog), Clear
 * Screen, Clear Scrollback, Reset, window sizes, and three settings kept
 * with the desktop's: the bell's beep, the cursor's shape, and a key typed
 * going back to the bottom.
 */
#define TCOLS	110
#define TROWS	28
#define TSBW	16		/* the scroll bar */
#ifdef MMUMAC
#define SBSIZE	65536		/* the scrollback: lines as [len][chars][len] */
#else
#define SBSIZE	8192		/* the scrollback: lines as [len][chars][len] */
#endif
#define SBM	(SBSIZE - 1)
#ifdef APPMENUS
#define NT_MORE	1
#endif

struct term {
	int fd;				/* the pty's master */
	pid_t pid;
	int cols, rows;
	int cx, cy;			/* the cursor */
	int esc, par[NPAR], npar;	/* in an escape sequence */
	int dirty0, dirty1;		/* screen rows to draw again */
	int d0, d1;			/* and rows of the window's */
#ifdef APPDISK
	char run[64];			/* a ProFile program's copy: deleted with it */
#endif
	u8 *sb;				/* the scrollback (NULL: none) */
	int sb_tail, sb_used, nsb;	/* its oldest line, bytes, lines */
	unsigned long sb_total;		/* lines ever put in it */
	int view;			/* lines scrolled back (0: the screen) */
	u8 attr;			/* (ANSI's now: 1 bold, 2 a color -- a cell's bit 7) */
	int thumb_drawn;		/* (-1: none, -2: not drawn yet) */
	int sb_held, thumb_drag, thumb_dy;
	long long held_at;
#ifdef NT_MORE
	unsigned long anchor, cur;	/* the selection: line * 128 + column */
	int sel_on, sel_drag, words, serial;
#endif
	char cell[TROWS][TCOLS];
	/* (VT102's, for full-screen programs -- vim, htop, nano, less: TERM is
	 * vt102) the screen's reverse cells (a status bar; not the scrollback's),
	 * the scrolling region, the cursor saved, the modes */
	tattr rev[TROWS][TCOLS];
	int top, bot;			/* (the region's rows; bot -1: the last) */
	int sx, sy;
	u8 sattr;
	tattr srv, rv;			/* (rv: reverse now, SGR 7; the colors now) */
	u8 wrapnext, ckm, ins, priv, noauto;
	u8 gfx[2], so, gsel;		/* (DEC's line drawing: G0, G1; SO's G1; ESC ( or )) */
	char (*alt)[TCOLS];		/* (the main screen, kept while the alternate's up:
					 * ?1049 -- vim's gone, the shell's screen as it was) */
	tattr (*altrev)[TCOLS];
	int altx, alty;
};

/* the settings: beep at the bell, an underline for the cursor, a key typed
 * goes back to the bottom; white on black (else black on white), and bold
 * and colored text shown bold; the desktop seen through it (frow_glass) */
static u8 nt_bell = 1, nt_under, nt_jump = 1, nt_dark = 1, nt_bold = 1, nt_glass;
#ifdef NT_MORE
static int nt_serial;
#endif

#ifdef APPDISK
static const char *term_run;		/* (new_terminal_cmd's next one's) */
#endif

/* ---- the scrollback ---- */

/* line i's offset (0: the oldest), from whichever end is nearer */
static int sb_off(struct term *t, int i)
{
	int o, k;

	if (i < t->nsb / 2) {
		for (o = t->sb_tail, k = 0; k < i; k++)
			o = (o + t->sb[o] + 2) & SBM;
		return o;
	}
	o = (t->sb_tail + t->sb_used) & SBM;
	for (k = t->nsb; k > i; k--)
		o = (o - t->sb[(o - 1) & SBM] - 2) & SBM;
	return o;
}

/* a row going off the top, kept: the lines dropped to make room */
static int sb_push(struct term *t, const char *row)
{
	int n, o, k, gone = 0;

	if (!t->sb)
		return 0;
	for (n = t->cols; n > 0 && row[n - 1] == ' '; n--)
		;
	while (SBSIZE - t->sb_used < n + 2 && t->nsb) {
		k = t->sb[t->sb_tail] + 2;
		t->sb_tail = (t->sb_tail + k) & SBM;
		t->sb_used -= k;
		t->nsb--;
		gone++;
	}
	o = (t->sb_tail + t->sb_used) & SBM;
	t->sb[o] = n;
	for (k = 0; k < n; k++)
		t->sb[(o + 1 + k) & SBM] = row[k];
	t->sb[(o + 1 + n) & SBM] = n;
	t->sb_used += n + 2;
	t->nsb++;
	t->sb_total++;
	return gone;
}

/* line L (counted since the start) into out, t->cols wide: its length
 * without the blanks at the end, or -1 if it's gone */
/* (a line's text as text: not bold, a blank kept for what wasn't ASCII) */
static void t_plain(char *b, int n)
{
	for (; n > 0; n--, b++)
		if ((*b &= 0x7f) == 0x7f)
			*b = '?';
}

static int t_line(struct term *t, unsigned long L, char *out)
{
	unsigned long base = t->sb_total - t->nsb;
	int n, k, o;

	memset(out, ' ', TCOLS);
	if (L >= t->sb_total) {
		if (L - t->sb_total >= (unsigned long)t->rows)
			return -1;
		memcpy(out, t->cell[L - t->sb_total], t->cols);
		for (n = t->cols; n > 0 && out[n - 1] == ' '; n--)
			;
		return n;
	}
	if (L < base)
		return -1;
	o = sb_off(t, L - base);
	n = t->sb[o];
	for (k = 0; k < n && k < TCOLS; k++)
		out[k] = t->sb[(o + 1 + k) & SBM];
	return n;
}

/* the line shown in the window's row d */
static unsigned long d_line(struct term *t, int d)
{
	return t->sb_total - t->view + d;
}

static void term_dirty(struct term *t, int row)
{
	if (row < t->dirty0)
		t->dirty0 = row;
	if (row + 1 > t->dirty1)
		t->dirty1 = row + 1;
}

/* rows of the window's (not the screen's), to draw again */
static void d_dirty(struct term *t, int d0, int d1)
{
	d0 = max(d0, 0);
	d1 = min(d1, t->rows);
	if (d0 >= d1)
		return;
	t->d0 = min(t->d0, d0);
	t->d1 = max(t->d1, d1);
}

#ifdef NT_MORE
/* the selection's columns in line L: [*c0, *c1), or 0 */
static int sel_cols(struct term *t, unsigned long L, int *c0, int *c1)
{
	unsigned long a = min(t->anchor, t->cur), b = max(t->anchor, t->cur);

	if (!t->sel_on || L < a / 128 || L > b / 128)
		return 0;
	*c0 = L == a / 128 ? (int)(a % 128) : 0;
	*c1 = L == b / 128 ? (int)(b % 128) : TCOLS;
	return *c0 < *c1;
}

/* the selection's lines, to draw again */
static void sel_dirty(struct term *t)
{
	unsigned long a = min(t->anchor, t->cur) / 128, b = max(t->anchor, t->cur) / 128,
		      top = d_line(t, 0);

	if (b + 1 <= top || a >= top + t->rows)
		return;
	d_dirty(t, a < top ? 0 : (int)(a - top), (int)(b + 1 - top));
}

static void sel_clear(struct term *t)
{
	if (!t->sel_on)
		return;
	sel_dirty(t);
	t->sel_on = 0;
}
#endif

/* ---- drawing ---- */

/* the scroll bar's thumb: its top (window-relative), or -1 */
static int t_thumb(struct win *w)
{
	struct term *t = w->data;
	int track = w->h - 2 * TSBW;

	if (!t->nsb || track <= TSBW)
		return -1;
	return TSBW + (int)((long)(track - TSBW) * (t->nsb - t->view) / t->nsb);
}

static void term_bar(struct win *w)
{
	struct term *t = w->data;
	int x = w->x + w->w - TSBW, y = w->y, i, ty = t_thumb(w);

#ifdef COLOR8
	vbar8(x, y, w->h, TSBW, ty >= 0 ? y + ty : -1);
	t->thumb_drawn = ty;
	return;
#endif

	/* (each part drawn once: on the screen itself, all of it white first
	 * and then its gray and thumb was seen -- it flashed as it scrolled) */
	fill(x, y, x + 1, y + w->h, BLACK);
	fill(x + 1, y, x + TSBW, y + TSBW - 1, WHITE);
	fill(x + 1, y + w->h - TSBW + 1, x + TSBW, y + w->h, WHITE);
	fill(x, y + TSBW - 1, x + TSBW, y + TSBW, BLACK);
	fill(x, y + w->h - TSBW, x + TSBW, y + w->h - TSBW + 1, BLACK);
	for (i = 0; i < 5; i++) {		/* the arrows */
		fill(x + 8 - i, y + 4 + i, x + 9 + i, y + 5 + i, BLACK);
		fill(x + 8 - i, y + w->h - 5 - i, x + 9 + i, y + w->h - 4 - i, BLACK);
	}
	if (ty >= 0) {
		fill(x + 1, y + TSBW, x + TSBW, y + ty, GRAY);
		fill(x + 1, y + ty + 1, x + TSBW - 1, y + ty + TSBW - 1, WHITE);
		rect(x, y + ty, TSBW, TSBW, BLACK);
		fill(x + 1, y + ty + TSBW, x + TSBW, y + w->h - TSBW, GRAY);
	} else
		fill(x + 1, y + TSBW, x + TSBW, y + w->h - TSBW, WHITE);
	t->thumb_drawn = ty;
}

#ifdef COLOR8
/* n cells at x, y as frow drew them (black and white), their colors put
 * in: each pixel of the letter its color, the rest its background's --
 * swapped where the run's shown inverted (reverse, selected, the cursor) */
static void term_recolor(int x, int y, const tattr *a, int n, int inv)
{
	u8 ink = inv ^ nt_dark ? C_WHITE : C_BLACK;
	int k, r, r0 = max(0, clip.y0 - y), r1 = min(TFH, clip.y1 - y);
	int x0 = max(clip.x0, 0), x1 = min(clip.x1, surf_w);

	for (k = 0; k < n; k++) {
		u8 fg = nt_dark ? C_WHITE : C_BLACK, bg = nt_dark ? C_BLACK : C_WHITE, q;
		int cx = x + k * TFW, px;

		if (!(a[k] & (TA_FGM | TA_BGM)))
			continue;
		if (a[k] & 0x10000u)
			fg = (u8)(a[k] >> 8);
		if (a[k] & 0x2000000u)
			bg = (u8)(a[k] >> 17);
		if (inv)
			q = fg, fg = bg, bg = q;
		for (r = r0; r < r1; r++) {
			u8 *d = fb[(y + r) * stride].p;

			for (px = max(cx, x0); px < min(cx + TFW, x1); px++)
				d[px] = d[px] == ink ? fg : bg;
		}
	}
}

/* (a pixel of c's glyph in nt_font, at row r, column px of its cell -- the
 * font's own, scaled; past the cell, none) */
static int tbit(u8 c, int r, int px)
{
	const struct nt_font *f = &nt_fonts[nt_font];

	if (r < 0 || px < 0 || r >= f->h * f->sc || px >= f->w * f->sc)
		return 0;
	return (f->g[cell_glyph(c) * f->h + r / f->sc] & (0x80 >> (px / f->sc))) != 0;
}

/* (a glyph's row r, scaled, as bits: its first pixel the top bit -- worked
 * out once for each font, not each pixel each time it's drawn) */
static u32 tf_tab[95][32];
static int tf_of = -1;

static u32 tf_bits(u8 c, int r)
{
	const struct nt_font *f = &nt_fonts[nt_font];
	int g, rr, px;

	if (tf_of != nt_font) {
		for (g = 0; g < 95; g++)
			for (rr = 0; rr < 32; rr++) {
				u32 m = 0;

				for (px = 0; rr < f->h * f->sc && px < f->w * f->sc && px < 32; px++)
					if (f->g[g * f->h + rr / f->sc] & (0x80 >> (px / f->sc)))
						m |= 0x80000000u >> px;
				tf_tab[g][rr] = m;
			}
		tf_of = nt_font;
	}
	if (r < 0 || r >= 32)
		return 0;
	g = cell_glyph(c);
	return g >= 0 && g < 95 ? tf_tab[g][r] : 0;
}

/*
 * n cells at x, y in the terminal's bigger fonts (nt_font): as frow, its
 * glass rows, and term_recolor do the 6x13 between them -- inv the run's
 * inverted (reverse, selected, the cursor); bold (frow_bold), a pixel
 * wider; colors (frow_ta); seen through (frow_glass), the letters' line
 * round them over the desktop's tint.
 */
static void tfrow(int x, int y, const char *t, int n, int inv)
{
	int cw = TFW, ch = TFH, k, r, px;
	int r0 = max(0, clip.y0 - y), r1 = min(ch, clip.y1 - y);
	int x0 = max(x, max(clip.x0, 0)), x1 = min(x + n * cw, min(clip.x1, surf_w));
	int glass = frow_glass != 0, dark = nt_dark;
	const u8 *sh = dark ? shade_dk : shade_lt;

	if (x0 >= x1 || r0 >= r1)
		return;
	for (k = 0; k < n; k++) {
		int cx = x + k * cw, b = frow_bold && (t[k] & 0x80);
		u8 c = frow_bold ? t[k] & 0x7f : (u8)t[k];
		tattr a = frow_ta ? frow_ta[k] : 0;
		u8 fg = dark ? C_WHITE : C_BLACK, bg = dark ? C_BLACK : C_WHITE, line = bg, q;
		int hasbg = (a & 0x2000000u) != 0;

		if (cx + cw <= x0 || cx >= x1)
			continue;
		if (a & 0x10000u)
			fg = (u8)(a >> 8);
		if (hasbg)
			bg = (u8)(a >> 17);
		if (inv)
			q = fg, fg = bg, bg = q;
		for (r = r0; r < r1; r++) {
			u8 *d = fb[(y + r) * stride].p;
			const u8 *bk = glass && DESK8 ? desk_pic8 + (long)(y + r) * SW : NULL;
			u32 on = tf_bits(c, r), e = 0;

			if (b)
				on |= on >> 1;
			if (glass && !hasbg) {	/* (the line round the letters: what's
						 * on within a pixel of it, bold's two) */
				int dy;

				for (dy = -1; dy <= 1; dy++) {
					u32 m = tf_bits(c, r + dy);

					e |= m | m << 1 | m >> 1 | (b ? m >> 2 : 0);
				}
			}
			for (px = max(0, x0 - cx); px < cw && cx + px < x1; px++) {
				u32 bit = 0x80000000u >> px;

				if (on & bit)
					d[cx + px] = fg;
				else if (!glass || hasbg)
					d[cx + px] = bg;
				else if (e & bit)
					d[cx + px] = line;
				else
					d[cx + px] = sh[bk ? bk[cx + px] : glass_back8(cx + px, y + r)];
			}
		}
	}
}
#endif

/* the window's row d, columns c0 to c1 */
static void term_row(struct win *w, int d, int c0, int c1)
{
	struct term *t = w->data;
	unsigned long L = d_line(t, d);
	char buf[TCOLS];
	int y = w->y + d * TFH, s0 = 0, s1 = 0, cur = -1, c, k;

	t_line(t, L, buf);
	if (L == t->sb_total + t->cy)
		cur = t->cx;
#ifdef NT_MORE
	if (!sel_cols(t, L, &s0, &s1))
		s0 = s1 = 0;
#endif
	for (c = c0, k = 0; c < c1; c++)	/* (bold cells: shown so, or not) */
		if (buf[c] & 0x80) {
			if (!nt_bold)
				buf[c] &= 0x7f;
			k = 1;
		}
	frow_bold = k && nt_bold;
	{
	/* (the screen's reverse cells: a status bar's) */
	const tattr *rv = L >= t->sb_total && L - t->sb_total < (unsigned long)t->rows ? t->rev[L - t->sb_total] : NULL;
#define T_INV(k)	(((k) >= s0 && (k) < s1) ^ ((k) == cur && !nt_under) ^ (rv && (rv[k] & 1)))
	/* runs of cells alike: inverted (selected, reverse, or the block cursor) or not */
	for (c = c0; c < c1; c = k) {
		int inv = T_INV(c);

		for (k = c + 1; k < c1 && T_INV(k) == inv && k != cur; k++)
			;
		if (c == cur)
			k = c + 1;
		frow_glass = nt_glass && !inv ? (nt_dark ? 1 : 2) : 0;	/* (selected, the
								 * cursor: solid) */
#ifdef COLOR8
		frow_ta = rv ? rv + c : NULL;
#endif
#ifdef COLOR8
		if (nt_font)			/* (a bigger font: all of it, its own way) */
			tfrow(w->x + c * TFW, y, buf + c, k - c, inv);
		else
#endif
		frow(w->x + c * TFW, y, buf + c, k - c, inv ^ nt_dark);
#ifdef COLOR8
		if (rv && !frow_glass && !nt_font)	/* (its colored cells: their pixels recolored) */
			term_recolor(w->x + c * TFW, y, rv + c, k - c, inv);
		frow_ta = NULL;
#endif
		frow_glass = 0;
		if (c == cur && nt_under)
			fill(w->x + c * TFW, y + TFH - 2, w->x + c * TFW + TFW, y + TFH - 1,
			     (c >= s0 && c < s1) ^ nt_dark ? WHITE : BLACK);
	}
#undef T_INV
	}
	frow_bold = 0;
}

static void term_draw(struct win *w, struct rect r)
{
	struct term *t = w->data;
	int tx1 = w->x + w->w - TSBW;
	int row0 = max(0, (r.y0 - w->y) / TFH), row1 = min(t->rows, (r.y1 - w->y + TFH - 1) / TFH);
	int col0 = max(0, (r.x0 - w->x) / TFW), col1 = min(t->cols, (r.x1 - w->x + TFW - 1) / TFW);
	int row;

	for (row = row0; row < row1; row++)
		term_row(w, row, col0, col1);
	/* what's past the cells */
	if (nt_glass) {
		glass_fill(w->x + t->cols * TFW, r.y0, min(r.x1, tx1), r.y1, nt_dark);
		glass_fill(r.x0, w->y + t->rows * TFH, min(r.x1, tx1), r.y1, nt_dark);
	} else {
		fill(w->x + t->cols * TFW, r.y0, min(r.x1, tx1), r.y1, nt_dark ? BLACK : WHITE);
		fill(r.x0, w->y + t->rows * TFH, min(r.x1, tx1), r.y1, nt_dark ? BLACK : WHITE);
	}
	if (r.x1 > tx1)
		term_bar(w);
}

/* is all of the window's content showing (none in front of it)? */
static int w_clear(struct win *w)
{
	struct rect c = w_content(w);
	int i;

	if (w->tile || c.x0 < 0 || c.y0 < MBH || c.x1 > SW || c.y1 > SH)
		return 0;
	if (DOCK_SHOWN && !r_empty(r_and(c, dock_reach())))	/* (the Dock over it) */
		return 0;
	for (i = win_index(w) + 1; i < nwins; i++)
		if (!wins[i]->tile && !r_empty(r_and(c, w_outer(wins[i]))))
			return 0;
	return 1;
}

/* r drawn: straight onto the screen if nothing's in front, else repaint */
static void term_put_r(struct win *w, struct rect r)
{
	if (w_clear(w) && !nt_glass) {	/* (seen through: drawn aside, put at once --
					 * all of it again each scroll, not seen wiped) */
		struct rect old = clip;

		ptr_hide_r(r);
		clip = r;
		term_draw(w, clip);
		clip = old;
	} else
		repaint(r);
}

/* what changed, drawn */
static void term_flush(struct win *w)
{
	struct term *t = w->data;
	int d0 = t->d0, d1 = t->d1;

	if (quiet() || w->tile)
		return;
	if (t->dirty0 < t->dirty1) {
		d0 = min(d0, t->dirty0 + t->view);
		d1 = max(d1, min(t->dirty1 + t->view, t->rows));
	}
	if (nt_glass && d1 - d0 > 3) {	/* (seen through, scrolled: all of it again --
					 * not more than once a second while the lines
					 * come; the rest of them, after) */
		long long now = now_ms();

		if (now - glass_at < 1000) {	/* (each ~0.9 s in MAME: once a second) */
			glass_due = 1;
			return;
		}
		glass_at = now;
	}
	t->dirty0 = t->d0 = TROWS;
	t->dirty1 = t->d1 = 0;
	if (d0 < d1)
		term_put_r(w, R(w->x, w->y + d0 * TFH, w->x + w->w - TSBW,
				w->y + min(d1 * TFH, w->h)));
	if (t_thumb(w) != t->thumb_drawn)
		term_put_r(w, R(w->x + w->w - TSBW, w->y, w->x + w->w, w->y + w->h));
}

/* the window's rows moved by k (k > 0: down), the pixels, if all of it
 * shows; else 0 */
static int term_shift(struct win *w, int k)
{
	struct term *t = w->data;
	int bytes = (t->cols * TFW + 7) / 8, n = t->rows - abs(k), y;
	pixb *base = fb + (w->x >> 3);

	if (quiet() || !w_clear(w) || n <= 0 || t->rows * TFH > w->h || nt_glass)
		return 0;		/* (seen through: drawn again, the desktop stays) */
	ptr_hide_r(w_content(w));
#ifdef AMIGA
	if (rom_gfx) {
		rom_copy(&rom_scr, w->x, w->y + max(-k, 0) * TFH, &rom_scr, w->x,
			 w->y + max(k, 0) * TFH, t->cols * TFW, n * TFH);
		return 1;
	}
#endif
	if (k > 0)
		for (y = w->y + t->rows * TFH - 1; y >= w->y + k * TFH; y--)
			memcpy(base + y * STRIDE, base + (y - k * TFH) * STRIDE, bytes * sizeof(pixb));
	else
		for (y = w->y; y < w->y + n * TFH; y++)
			memcpy(base + y * STRIDE, base + (y - k * TFH) * STRIDE, bytes * sizeof(pixb));
	/* (a byte cut by the scroll bar's edge: it, again) */
	if (t->cols * TFW + 8 > w->w - TSBW)
		t->thumb_drawn = -2;
	return 1;
}

/* the view at v lines back */
static void term_view_to(struct win *w, int v)
{
	struct term *t = w->data;
	int k;

	v = max(0, min(v, t->nsb));
	k = v - t->view;
	if (!k)
		return;
	t->view = v;
	if (abs(k) < t->rows && term_shift(w, k)) {
		if (k > 0)
			d_dirty(t, 0, k);
		else
			d_dirty(t, t->rows + k, t->rows);
	} else
		d_dirty(t, 0, t->rows);
	/* (the cursor's row: it moved with the rest, or showed it there) */
	d_dirty(t, t->cy + t->view, t->cy + t->view + 1);
	d_dirty(t, t->cy + t->view - k, t->cy + t->view - k + 1);
	term_flush(w);
}

static void term_scroll(struct win *w)
{
	struct term *t = w->data;
	int r, gone;

#ifdef NT_MORE
	/* (lines that go out of the scrollback, selected: not any more) */
	if (t->sel_on && t->nsb && min(t->anchor, t->cur) / 128 < t->sb_total - t->nsb + 1)
		sel_clear(t);
#endif
	gone = sb_push(t, t->cell[0]);
	for (r = 0; r < t->rows - 1; r++) {
		memcpy(t->cell[r], t->cell[r + 1], TCOLS);
		memcpy(t->rev[r], t->rev[r + 1], sizeof(t->rev[0]));
	}
	memset(t->cell[t->rows - 1], ' ', TCOLS);
	memset(t->rev[t->rows - 1], 0, sizeof(t->rev[0]));
	if (t->view) {			/* scrolled back: what's shown stays */
		t->view = min(t->view + 1 - gone, t->nsb);
		if (gone)
			d_dirty(t, 0, t->rows);
		return;
	}
	if (term_shift(w, -1)) {	/* showing whole: the pixels up */
		/* (rows not drawn yet moved up too: still to draw, there) */
		if (t->dirty0 < t->dirty1) {
			t->dirty0 = max(0, t->dirty0 - 1);
			t->dirty1--;
		}
		if (t->d0 < t->d1) {
			t->d0 = max(0, t->d0 - 1);
			t->d1--;
		}
		term_dirty(t, t->rows - 1);
		term_dirty(t, t->rows - 2);	/* (the cursor was there) */
	} else {
		t->dirty0 = 0;
		t->dirty1 = t->rows;
	}
}

/* the scrolling region's last row */
static int t_bot(struct term *t)
{
	return t->bot > t->top && t->bot < t->rows ? t->bot : t->rows - 1;
}

/* rows a..b moved up n (n < 0: down), blank rows in: a region scrolled, a
 * line inserted or deleted */
static void t_rscroll(struct term *t, int a, int b, int n)
{
	int r, k = n < 0 ? -n : n;

	if (a > b || !k)
		return;
	if (k > b - a + 1)
		k = b - a + 1;
	if (n > 0) {
		for (r = a; r <= b - k; r++) {
			memcpy(t->cell[r], t->cell[r + k], TCOLS);
			memcpy(t->rev[r], t->rev[r + k], sizeof(t->rev[0]));
		}
		for (; r <= b; r++) {
			memset(t->cell[r], ' ', TCOLS);
			memset(t->rev[r], 0, sizeof(t->rev[0]));
		}
	} else {
		for (r = b; r >= a + k; r--) {
			memcpy(t->cell[r], t->cell[r - k], TCOLS);
			memcpy(t->rev[r], t->rev[r - k], sizeof(t->rev[0]));
		}
		for (; r >= a; r--) {
			memset(t->cell[r], ' ', TCOLS);
			memset(t->rev[r], 0, sizeof(t->rev[0]));
		}
	}
	term_dirty(t, a);
	term_dirty(t, b);
}

/* down a line: at the region's bottom, the region scrolled (the whole
 * screen's, the main one's: into the scrollback, as ever) */
static void term_newline(struct win *w)
{
	struct term *t = w->data;

	term_dirty(t, t->cy);
	t->wrapnext = 0;
	if (t->cy == t_bot(t)) {
		if (t->top == 0 && t_bot(t) == t->rows - 1 && !t->alt)
			term_scroll(w);
		else
			t_rscroll(t, t->top, t_bot(t), 1);
	} else if (t->cy < t->rows - 1)
		t->cy++;
	term_dirty(t, t->cy);
}

/* up a line (ESC M): at the region's top, the region scrolled down */
static void term_rindex(struct term *t)
{
	term_dirty(t, t->cy);
	t->wrapnext = 0;
	if (t->cy == t->top)
		t_rscroll(t, t->top, t_bot(t), -1);
	else if (t->cy > 0)
		t->cy--;
	term_dirty(t, t->cy);
}

/* the alternate screen (?1049h: a full-screen program's), or back */
static void term_alt(struct term *t, int on)
{
	if (on && !t->alt) {
		t->alt = malloc(sizeof(t->cell));
		t->altrev = malloc(sizeof(t->rev));
		if (!t->alt || !t->altrev) {
			free(t->alt);
			free(t->altrev);
			t->alt = NULL;
			t->altrev = NULL;
			return;
		}
		memcpy(t->alt, t->cell, sizeof(t->cell));
		memcpy(t->altrev, t->rev, sizeof(t->rev));
		t->altx = t->cx, t->alty = t->cy;
		memset(t->cell, ' ', sizeof(t->cell));
		memset(t->rev, 0, sizeof(t->rev));
	} else if (!on && t->alt) {
		memcpy(t->cell, t->alt, sizeof(t->cell));
		memcpy(t->rev, t->altrev, sizeof(t->rev));
		free(t->alt);
		free(t->altrev);
		t->alt = NULL;
		t->altrev = NULL;
		t->cx = t->altx, t->cy = t->alty;
	} else
		return;
	t->dirty0 = 0;
	t->dirty1 = t->rows;
}

/* everything as it starts (ESC c, Reset) */
static void term_modes_reset(struct term *t)
{
	if (t->alt)
		term_alt(t, 0);
	t->top = 0;
	t->bot = -1;
	t->rv = t->attr = 0;
	t->wrapnext = t->ckm = t->ins = t->noauto = 0;
	t->gfx[0] = t->gfx[1] = t->so = 0;
}

/* the screen cleared but for the cursor's line, at the top */
static void term_clear(struct win *w)
{
	struct term *t = w->data;

	memmove(t->cell[0], t->cell[t->cy], TCOLS);
	memmove(t->rev[0], t->rev[t->cy], sizeof(t->rev[0]));
	memset(t->cell[1], ' ', (TROWS - 1) * TCOLS);
	memset(t->rev[1], 0, (TROWS - 1) * sizeof(t->rev[0]));
	t->cy = 0;
	t->dirty0 = 0;
	t->dirty1 = t->rows;
}

/* the bell: a beep, if it's wanted (not more than four a second) */
#ifdef SND_PANEL
/*
 * Sound, the Settings panel's: the volume (the kernel's, 0 none to 7) and
 * the alert sound (an app's nug_beep, NugTerm's bell, the desktop's own).
 * Notes as the kernel takes them (sound.c, the SDK's struct nug_note).
 */
struct snote { u16 hz, hz2, ms; u8 vol, flags; };
static int snd_alert = 1;
static const char *const alert_names[] = { "Beep", "Chime", "Click", "Boing", "Drip", "None" };
#define NALERT	6

static void snd_notes(const struct snote *n, int k)
{
	static int fd = -2;

	if (fd == -2)
		fd = open("/dev/sound", O_WRONLY | O_NONBLOCK);
	if (fd >= 0)
		write(fd, n, k * sizeof(*n));
}

#ifdef SE30
/*
 * The SE/30's alert sounds sampled (its Apple Sound Chip: the kernel's
 * /dev/pcm, 8-bit at 22,257 a second): the same five, made here as they're
 * first wanted -- sine waves and their partials under an envelope, as a
 * bell's or a drop's, not the Plus's square waves -- and kept.
 */
#define PCM_RATE	22257
#define PCM_DROP	_IO('S', 1)
#define PSTEP(hz)	((u32)(hz) * 192972u)	/* (2^32 / 22,257: a sample's turn) */
static signed char sine_t[256];

static void sine_init(void)
{
	int i;

	for (i = 0; i < 256; i++) {	/* (Bhaskara's: within a percent) */
		int t = i & 127, a = t * (128 - t);

		sine_t[i] = (i < 128 ? 1 : -1) * (127 * 16 * a / (5 * 128 * 128 - 4 * a));
	}
}

#define SIN(ph)	sine_t[(ph) >> 24]

struct partial { int ratio, amp, decay; };	/* ratio in 256ths, amp of 256, decay: its
						 * 65536ths a sample (smaller, sooner gone) */

/* one struck note at hz into o (added): its partials, each its own decay */
static void pcm_bell(int *o, int n, int at, int hz, const struct partial *p, int np, int attack)
{
	int k, i;

	for (k = 0; k < np; k++) {
		u32 ph = 0, st = PSTEP(hz) / 256 * p[k].ratio;
		unsigned env = p[k].amp << 16;

		for (i = at; i < n; i++) {
			int a = env >> 16;

			if (i - at < attack)
				a = a * (i - at) / attack;
			o[i] += SIN(ph) * a;
			ph += st;
			env = (unsigned)((unsigned long long)env * p[k].decay >> 16);
			if (env < 0x10000)
				break;
		}
	}
}

/* a sine gliding from hz to hz2 (ms), its height falling: into o */
static void pcm_glide(int *o, int n, int at, int hz, int hz2, int ms, int amp, int decay, int wob)
{
	int len = ms * PCM_RATE / 1000, i;
	u32 ph = 0, wph = 0;
	unsigned env = amp << 16;

	for (i = 0; i < len && at + i < n; i++) {
		int f = hz + (hz2 - hz) * i / len;

		if (wob)	/* (a spring's wobble) */
			f += f * SIN(wph) / 127 * wob / 100;
		wph += PSTEP(17);
		o[at + i] += SIN(ph) * (int)(env >> 16) * (i < 40 ? i : 40) / 40;
		ph += PSTEP(f);
		env = (unsigned)((unsigned long long)env * decay >> 16);
	}
}

static int pcm_make(int a, unsigned char *out, int cap)
{
	static const struct partial beep[] = { { 256, 150, 65500 }, { 512, 40, 65470 }, { 768, 15, 65440 } };
	static const struct partial bell[] = { { 256, 120, 65515 }, { 707, 45, 65480 }, { 1382, 25, 65440 },
					       { 2048, 10, 65400 } };
	static int acc[16384];
	int n = 0, i, peak = 1;
	u32 lfsr = 0xACE1;

	memset(acc, 0, sizeof(acc));
	switch (a) {
	case 0:		/* Beep: a soft 880 Hz */
		n = PCM_RATE * 3 / 10;
		pcm_bell(acc, n, 0, 880, beep, 3, 60);
		break;
	case 1:		/* Chime: two bell notes, a third apart */
		n = PCM_RATE * 7 / 10;
		pcm_bell(acc, n, 0, 1047, bell, 4, 30);
		pcm_bell(acc, n, PCM_RATE * 12 / 100, 1319, bell, 4, 30);
		break;
	case 2:		/* Click: a short tap */
		n = PCM_RATE * 3 / 100;
		for (i = 0; i < n; i++) {
			int e = 140 * (n - i) / n;

			lfsr = lfsr >> 1 ^ (-(lfsr & 1) & 0xB400u);
			acc[i] = ((int)(lfsr & 255) - 128) * e * (i < 30 ? 1 : 0) / 2 +
				 SIN(PSTEP(2400) * i) * e;
		}
		break;
	case 3:		/* Boing: a spring, up and back */
		n = PCM_RATE * 45 / 100;
		pcm_glide(acc, n, 0, 260, 700, 90, 150, 65530, 6);
		pcm_glide(acc, n, PCM_RATE * 9 / 100, 700, 240, 340, 150, 65522, 8);
		break;
	case 4:		/* Drip: a drop, and its echo */
		n = PCM_RATE / 4;
		pcm_glide(acc, n, 0, 1500, 650, 70, 160, 65480, 0);
		pcm_glide(acc, n, PCM_RATE * 13 / 100, 1400, 700, 60, 50, 65470, 0);
		break;
	}
	if (n > cap)
		n = cap;
	for (i = 0; i < n; i++)
		peak = max(peak, abs(acc[i]));
	for (i = 0; i < n; i++)	/* (its loudest 100 of 127: room for the notes) */
		out[i] = 0x80 + acc[i] * 100 / peak;
	return n;
}

/* alert a, sampled (0: no /dev/pcm -- the notes instead) */
static int alert_pcm(int a)
{
	static int fd = -2, len[NALERT];
	static unsigned char *snd[NALERT];

	if (fd == -2) {
		fd = open("/dev/pcm", O_WRONLY | O_NONBLOCK);
		sine_init();
	}
	if (fd < 0 || a < 0 || a >= NALERT - 1)
		return fd >= 0;
	if (!snd[a] && (snd[a] = malloc(16384)))
		len[a] = pcm_make(a, snd[a], 16384);
	if (!snd[a])
		return 0;
	ioctl(fd, PCM_DROP);	/* (the last one's cut off) */
	(void)!write(fd, snd[a], len[a]);
	return 1;
}
#endif

static void alert_play(int a)
{
	static const struct snote beep[] = { { 880, 0, 140, 200, 1 } };
	static const struct snote chime[] = { { 1047, 0, 110, 190, 1 }, { 1319, 0, 200, 190, 1 } };
	static const struct snote click[] = { { 2000, 0, 20, 220, 1 } };
	static const struct snote boing[] = { { 300, 700, 80, 200, 0 }, { 700, 260, 170, 200, 1 } };
	static const struct snote drip[] = { { 1600, 700, 90, 200, 1 } };

#ifdef SE30
	if (alert_pcm(a))
		return;
#endif
	switch (a) {
	case 0: snd_notes(beep, 1); break;
	case 1: snd_notes(chime, 2); break;
	case 2: snd_notes(click, 1); break;
	case 3: snd_notes(boing, 2); break;
	case 4: snd_notes(drip, 1); break;
	}
}

/* the volume changed: a low tick, as loud as it's now */
static void vol_tick(void)
{
	static const struct snote tick[] = { { 520, 0, 50, 220, 1 } };

	snd_notes(tick, 1);
}

static void snd_set_vol(int v)
{
	int fd = open("/proc/macplus_volume", O_WRONLY);
	char c = '0' + v;

	if (v != snd_vol && !vol_open)		/* (the bar's speaker as loud) */
		repaint(R(VOL_X - 3, 0, VOL_X + 19, MBH - 1));
	snd_vol = v;
	if (fd >= 0) {
		write(fd, &c, 1);
		close(fd);
	}
}

/*
 * The bar's speaker, clicked: a slider under it, the volume (its foot none),
 * drawn over what's there (kept, put back when it goes) as a menu is. A
 * press on the speaker dragged down to it and let go: set, and gone; a
 * click: it stays for clicks and drags, till a click elsewhere.
 */
#define VP_W	29
#define VP_H	98
#define VP_X	(VOL_X + 8 - VP_W / 2)
#define VP_Y	(MBH - 1)
#define VP_CX	(VP_X + VP_W / 2)
#define VP_KY(v)	(VP_Y + 14 + (7 - (v)) * 10)	/* (the knob's middle, at v) */

static pixb *vol_under;
static int vol_bx, vol_bw;
static int vol_down, vol_drag, vol_sticky, vol_moved;
static struct win *st_win;
static void close_menu(void);
static void prefs_save(void);

static struct rect vol_rect(void)
{
	return R(VP_X, VP_Y, VP_X + VP_W + 1, VP_Y + VP_H + 1);	/* (its shadow too) */
}

static void vol_icon_now(void)
{
	struct rect old = clip;

	ptr_hide_r(R(VOL_X - 3, 0, VOL_X + 19, MBH - 1));
	clip = R(0, 0, SW, SH);
	draw_vol_icon();
	clip = old;
}

/* (drawn aside, then put on the screen at once: no flicker as it moves) */
static void vol_draw(void)
{
	struct rect r = vol_rect(), old = clip;
	pixb *buf = malloc((r.y1 - r.y0) * STRIDE * sizeof(pixb));
	int ky = VP_KY(snd_vol);

	if (!buf)
		return;
	fb = buf - r.y0 * STRIDE;
	clip = r;
	fill(VP_X, VP_Y, VP_X + VP_W, VP_Y + VP_H, WHITE);
	rect(VP_X, VP_Y, VP_W, VP_H, BLACK);
	fill(VP_X + 1, VP_Y + VP_H, VP_X + VP_W + 1, VP_Y + VP_H + 1, BLACK);
	fill(VP_X + VP_W, VP_Y + 1, VP_X + VP_W + 1, VP_Y + VP_H, BLACK);
	rect(VP_CX - 2, VP_KY(7) - 2, 5, VP_KY(0) - VP_KY(7) + 5, BLACK);	/* the track */
	fill(VP_CX - 2, ky, VP_CX + 3, VP_KY(0) + 3, BLACK);		/* (filled up to it) */
	fill(VP_CX - 7, ky - 4, VP_CX + 8, ky + 5, WHITE);		/* the knob */
	rect(VP_CX - 7, ky - 4, 15, 9, BLACK);
	fill(VP_CX - 4, ky, VP_CX + 5, ky + 1, BLACK);
	fb = scr_fb;
	clip = old;
	ptr_hide_r(r);
	band_put(buf, r);
	free(buf);
}

static void vol_show(void)
{
	struct rect r = vol_rect();
	int y;

	if (open_menu >= 0)
		close_menu();
	ptr_hide_r(r);
	vol_bx = r.x0 >> 3;
	vol_bw = ((r.x1 + 7) >> 3) - vol_bx;
	vol_under = malloc(sizeof(pixb) * vol_bw * (r.y1 - r.y0));
	if (vol_under)
		for (y = r.y0; y < r.y1; y++)
			scr_cpy(vol_under + (y - r.y0) * vol_bw, fb + y * STRIDE + vol_bx, vol_bw * sizeof(pixb));
	vol_open = 1;
	vol_down = 1;
	vol_drag = vol_sticky = vol_moved = 0;
	vol_icon_now();
	vol_draw();
}

static void vol_hide(void)
{
	struct rect r = vol_rect();
	int y;

	ptr_hide_r(r);
	vol_open = vol_down = vol_drag = 0;
	if (vol_under) {
		for (y = r.y0; y < r.y1; y++)
			scr_cpy(fb + y * STRIDE + vol_bx, vol_under + (y - r.y0) * vol_bw, vol_bw * sizeof(pixb));
		free(vol_under);
		vol_under = NULL;
	} else
		repaint(r);
	vol_icon_now();
	if (vol_moved && st_win)	/* (Settings, its volume as now) */
		win_redraw(st_win);
	if (!r_empty(rep_pend)) {	/* (what changed while it was up) */
		r = rep_pend;
		rep_pend = R(0, 0, 0, 0);
		repaint(r);
	}
}

/* the pointer at y: the volume there */
static void vol_at(int y)
{
	int v = 7 - (y - VP_KY(7) + 5) / 10;

	if (y < VP_KY(7) - 5)
		v = 7;
	v = v < 0 ? 0 : v > 7 ? 7 : v;
	if (v == snd_vol)
		return;
	snd_set_vol(v);
	vol_moved = 1;
	vol_icon_now();
	vol_draw();
}

/*
 * The front panel's buttons (the Color Classic's: nugsound's
 * /proc/macplus_buttons): the volume as they set it -- the bar's speaker
 * and the Settings panel's -- and a box in the middle of the screen's lower
 * part, the speaker (or the screen's sun) twice as big, a minus before it or
 * a plus after it, the volume's level under it; gone 1.2 s after the last
 * press. Drawn over what's there (kept, put back when it goes), as the
 * volume slider is: drawn aside first, put there at once -- no flicker.
 */
#define OSD_W	140
#define OSD_H	80
#define OSD_X	((SW - OSD_W) / 2)
#define OSD_Y	(SH - OSD_H - 60)
static int btn_fd = -1;
static pixb *osd_under;
static int osd_bx, osd_bw, osd_vol_set;
static long long osd_until;

static struct rect osd_rect(void)
{
	return R(OSD_X, OSD_Y, OSD_X + OSD_W + 1, OSD_Y + OSD_H + 1);	/* (its shadow too) */
}

/* 16 bits a row, h rows: twice as big, 32 (two words) a row, 2h rows */
static void bits2x(const u16 *src, int h, u16 *dst)
{
	int r, i;

	for (r = 0; r < h; r++) {
		u32 v = 0;

		for (i = 0; i < 16; i++)
			if (src[r] & (0x8000 >> i))
				v |= 0xC0000000u >> (2 * i);
		dst[4 * r] = dst[4 * r + 2] = v >> 16;
		dst[4 * r + 1] = dst[4 * r + 3] = v & 0xffff;
	}
}

static void osd_draw(int bright, int sign, int level)
{
	static const u16 sun[16] = { 0x0100, 0x4104, 0x2008, 0x0380, 0x0FE0, 0x0FE0, 0x1FF0,
				     0xDFF6, 0x1FF0, 0x0FE0, 0x0FE0, 0x0380, 0x2008, 0x4104,
				     0x0100, 0x0000 };
	struct rect r = osd_rect(), old = clip;
	pixb *buf = malloc((r.y1 - r.y0) * STRIDE * sizeof(pixb));
	u16 src[16], big[32 * 2];
	int ih = bright ? 16 : 12, cx = OSD_X + OSD_W / 2, i;
	int iy = bright ? OSD_Y + (OSD_H - 32) / 2 : OSD_Y + 10, my = iy + 16;	/* (the screen's:
					 * no level under it -- in the middle) */

	if (!buf)
		return;
	if (bright)
		memcpy(src, sun, sizeof(sun));
	else
		vol_bits(src, level);
	bits2x(src, ih, big);
	fb = buf - r.y0 * STRIDE;
	clip = r;
	fill(OSD_X, OSD_Y, OSD_X + OSD_W, OSD_Y + OSD_H, WHITE);
	rect(OSD_X, OSD_Y, OSD_W, OSD_H, BLACK);
	fill(OSD_X + 1, OSD_Y + OSD_H, OSD_X + OSD_W + 1, OSD_Y + OSD_H + 1, BLACK);
	fill(OSD_X + OSD_W, OSD_Y + 1, OSD_X + OSD_W + 1, OSD_Y + OSD_H, BLACK);
	blit(cx - 16, iy + 16 - ih, 32, 2 * ih, big, P_SET);
	if (sign < 0)			/* (a minus before it) */
		fill(cx - 46, my - 2, cx - 28, my + 2, BLACK);
	if (sign > 0) {			/* (a plus after it) */
		fill(cx + 28, my - 2, cx + 46, my + 2, BLACK);
		fill(cx + 35, my - 9, cx + 39, my + 9, BLACK);
	}
	if (!bright)			/* (the level: seven steps) */
		for (i = 0; i < 7; i++) {
			int x = cx - (7 * 14 - 4) / 2 + i * 14, y = OSD_Y + OSD_H - 20;

			if (i < level)
				fill(x, y, x + 10, y + 9, BLACK);
			else
				rect(x, y, 10, 9, BLACK);
		}
	fb = scr_fb;
	clip = old;
	ptr_hide_r(r);
	band_put(buf, r);
	free(buf);
}

static void scr_touch(struct rect r);
static void osd_apps_again(struct rect r);

static int osd_b, osd_s, osd_l;		/* (what it shows: drawn again as it was) */
static int osd_lost;			/* (what was under it let go: not kept again
					 * while it's up -- the screen has the box) */

static void osd_show(int bright, int sign, int level)
{
	struct rect r = osd_rect();
	int y;

	osd_b = bright, osd_s = sign, osd_l = level;
	if (fb != scr_fb)		/* (drawing elsewhere: not now -- a game's full
					 * screen, it's drawn in the desktop's copy) */
		return;
	if (!osd_until) {		/* (up now: over everything -- an app drawing on
					 * the screen itself under it, its lease taken
					 * back first; aw_visible keeps it from them
					 * while it's up. GB Emu's frames drew over it,
					 * and it over them: a flicker) */
		osd_until = now_ms() + 1200;
		scr_touch(r);
	}
	if (!osd_under && !osd_lost) {	/* (the first: what's under it kept) */
		ptr_hide_r(r);
		osd_bx = r.x0 >> 3;
		osd_bw = ((r.x1 + 7) >> 3) - osd_bx;
		osd_under = malloc(sizeof(pixb) * osd_bw * (r.y1 - r.y0));
		if (osd_under)
			for (y = r.y0; y < r.y1; y++)
				scr_cpy(osd_under + (y - r.y0) * osd_bw, scr_fb + y * STRIDE + osd_bx,
				       osd_bw * sizeof(pixb));
	}
	osd_draw(bright, sign, level);
	osd_until = now_ms() + 1200;
}

/* (the screen drawn again under it, while it's up -- a window drawn whole,
 * the desktop: what was kept under it is old now, let go -- drawn again
 * when it goes, in place of it -- and the box put back over it) */
static void osd_after(struct rect r)
{
	if (!osd_until || fb != scr_fb || r_empty(r_and(r, osd_rect())))
		return;
	free(osd_under);
	osd_under = NULL;
	osd_lost = 1;
	osd_draw(osd_b, osd_s, osd_l);
}

static void osd_hide(void)
{
	struct rect r = osd_rect();
	int y;

	osd_until = 0;
	osd_lost = 0;
	if (osd_vol_set) {		/* (kept, as the slider's is) */
		osd_vol_set = 0;
		prefs_save();
	}
	if (fb != scr_fb)
		return;
	ptr_hide_r(r);
	if (osd_under) {
		for (y = r.y0; y < r.y1; y++)
			scr_cpy(scr_fb + y * STRIDE + osd_bx, osd_under + (y - r.y0) * osd_bw,
			       osd_bw * sizeof(pixb));
		free(osd_under);
		osd_under = NULL;
		osd_apps_again(r);	/* (an app's window there: drawn again by it, as
					 * it is now -- what was kept was its old frame) */
	} else {
		repaint(r);
		osd_apps_again(r);
	}
}

/* what a button did: "v+N" / "v-N" (the volume), "b+" / "b-" (the screen) --
 * NUGDESK_SCRIPT's "osd" too (a test's: QEMU's Mac has none) */
static void btn_line(const char *p)
{
	if (p[0] == 'v' && p[2] >= '0' && p[2] <= '7') {
		int v = p[2] - '0';

		if (v != snd_vol) {
			snd_vol = v;
			osd_vol_set = 1;
			if (!vol_open)
				vol_icon_now();
			if (st_win)
				win_redraw(st_win);
		}
		osd_show(0, p[1] == '+' ? 1 : -1, v);
	} else if (p[0] == 'b')
		osd_show(1, p[1] == '+' ? 1 : -1, 0);
}

static void btn_read(void)
{
	char b[128], *p, *e;
	int n = read(btn_fd, b, sizeof(b) - 1);

	if (n <= 0)
		return;
	b[n] = 0;
	for (p = b; (e = strchr(p, '\n')); p = e + 1) {
		*e = 0;
		btn_line(p);
	}
}
#endif

/* the alert sound (an app's nug_beep too) */
static void sys_beep(void)
{
#ifdef SND_PANEL
	static long long at;

	if (now_ms() - at < 250)
		return;
	at = now_ms();
	alert_play(snd_alert);
#endif
}

static void term_bell(void)
{
#ifdef NT_MORE
	if (nt_bell)
		sys_beep();
#endif
}

/* row r's cells a..b-1 blank */
static void t_blank(struct term *t, int r, int a, int b)
{
	a = max(0, a);
	b = min(TCOLS, b);
	if (a < b) {
		memset(&t->cell[r][a], ' ', b - a);
		memset(&t->rev[r][a], 0, (b - a) * sizeof(tattr));
	}
	term_dirty(t, r);
}

static void term_csi(struct win *w, char c)
{
	struct term *t = w->data;
	int n = t->npar ? t->par[0] : 0, n1 = n ? n : 1, i;

	term_dirty(t, t->cy);
	if (c != 'm' && c != 'n' && c != 'c')
		t->wrapnext = 0;
	switch (c) {
	case 'A': t->cy = max(0, t->cy - n1); break;
	case 'B': t->cy = min(t->rows - 1, t->cy + n1); break;
	case 'C': t->cx = min(t->cols - 1, t->cx + n1); break;
	case 'D': t->cx = max(0, t->cx - n1); break;
	case 'G': case '`': t->cx = min(t->cols - 1, max(0, n1 - 1)); break;
	case 'd': t->cy = min(t->rows - 1, max(0, n1 - 1)); break;
	case 'H':
	case 'f':
		t->cy = min(t->rows - 1, max(0, n1 - 1));
		t->cx = min(t->cols - 1, max(0, (t->npar > 1 && t->par[1] ? t->par[1] : 1) - 1));
		break;
	case 'J':
		if (n == 2) {
			memset(t->cell, ' ', sizeof(t->cell));
			memset(t->rev, 0, sizeof(t->rev));
			t->dirty0 = 0;
			t->dirty1 = t->rows;
		} else if (n == 1) {		/* (the start to the cursor) */
			for (i = 0; i < t->cy; i++)
				t_blank(t, i, 0, TCOLS);
			t_blank(t, t->cy, 0, t->cx + 1);
		} else {
			t_blank(t, t->cy, t->cx, TCOLS);
			for (i = t->cy + 1; i < t->rows; i++)
				t_blank(t, i, 0, TCOLS);
			t->dirty1 = t->rows;
		}
		break;
	case 'K':
		if (n == 0)
			t_blank(t, t->cy, t->cx, TCOLS);
		else if (n == 1)
			t_blank(t, t->cy, 0, t->cx + 1);
		else
			t_blank(t, t->cy, 0, TCOLS);
		break;
	case 'X':			/* (characters erased: n of them) */
		t_blank(t, t->cy, t->cx, t->cx + n1);
		break;
	case 'P':			/* (characters deleted: the rest of the line left) */
		n1 = min(n1, t->cols - t->cx);
		memmove(&t->cell[t->cy][t->cx], &t->cell[t->cy][t->cx + n1], t->cols - t->cx - n1);
		memmove(&t->rev[t->cy][t->cx], &t->rev[t->cy][t->cx + n1], (t->cols - t->cx - n1) * sizeof(tattr));
		t_blank(t, t->cy, t->cols - n1, t->cols);
		break;
	case '@':			/* (blanks inserted: the rest right) */
		n1 = min(n1, t->cols - t->cx);
		memmove(&t->cell[t->cy][t->cx + n1], &t->cell[t->cy][t->cx], t->cols - t->cx - n1);
		memmove(&t->rev[t->cy][t->cx + n1], &t->rev[t->cy][t->cx], (t->cols - t->cx - n1) * sizeof(tattr));
		t_blank(t, t->cy, t->cx, t->cx + n1);
		break;
	case 'L':			/* (lines inserted, in the region) */
		if (t->cy >= t->top && t->cy <= t_bot(t))
			t_rscroll(t, t->cy, t_bot(t), -n1);
		t->cx = 0;
		break;
	case 'M':			/* (lines deleted) */
		if (t->cy >= t->top && t->cy <= t_bot(t))
			t_rscroll(t, t->cy, t_bot(t), n1);
		t->cx = 0;
		break;
	case 'S':			/* (the region up n, down n) */
		t_rscroll(t, t->top, t_bot(t), n1);
		break;
	case 'T':
		t_rscroll(t, t->top, t_bot(t), -n1);
		break;
	case 'r': {			/* (the scrolling region: rows, from 1) */
		int a = n1 - 1, b = t->npar > 1 && t->par[1] ? t->par[1] - 1 : t->rows - 1;

		if (a < b && b < t->rows) {
			t->top = a;
			t->bot = b;
		} else {
			t->top = 0;
			t->bot = -1;
		}
		t->cx = t->cy = 0;
		break;
	}
	case 's':
		t->sx = t->cx, t->sy = t->cy;
		break;
	case 'u':
		t->cx = min(t->sx, t->cols - 1), t->cy = min(t->sy, t->rows - 1);
		break;
	case 'h':
	case 'l':
		for (i = 0; i < (t->npar ? t->npar : 1); i++) {
			int p = t->npar ? t->par[i] : 0, on = c == 'h';

			if (!t->priv) {
				if (p == 4)
					t->ins = on;	/* (insert mode) */
				continue;
			}
			if (p == 1)
				t->ckm = on;		/* (the arrows as ESC O A: vim's) */
			else if (p == 7)
				t->noauto = !on;
			else if (p == 47 || p == 1047 || p == 1049)
				term_alt(t, on);
		}
		break;
	case 'c':			/* (what it is: a VT102) */
		if (!t->priv && n == 0)
			write(t->fd, "\033[?6c", 5);
		break;
	case 'm':			/* (bold, a color: the cells shown bold; reverse) */
		for (i = 0; i < (t->npar ? t->npar : 1); i++) {
			int p = t->npar ? t->par[i] : 0;

			if (p == 0)
				t->attr = t->rv = 0;
			else if (p == 1 || p == 4)	/* (an underline: bold, the nearest) */
				t->attr |= 1;
			else if (p == 22 || p == 24)
				t->attr &= ~1;
			else if (p == 7)
				t->rv |= 1;
			else if (p == 27)
				t->rv &= ~(tattr)1;
#ifdef COLOR8	/* (the colors themselves: ANSI's 16, xterm's 256, 24-bit) */
			else if ((p >= 30 && p <= 37) || (p >= 90 && p <= 97))
				t->rv = (t->rv & ~TA_FGM) | TA_FG(ansi8(p >= 90 ? p - 90 + 8 : p - 30));
			else if ((p >= 40 && p <= 47) || (p >= 100 && p <= 107))
				t->rv = (t->rv & ~TA_BGM) | TA_BG(ansi8(p >= 100 ? p - 100 + 8 : p - 40));
			else if (p == 39)
				t->rv &= ~TA_FGM;
			else if (p == 49)
				t->rv &= ~TA_BGM;
			else if ((p == 38 || p == 48) && i + 1 < t->npar) {
				int k = -1;

				if (t->par[i + 1] == 5 && i + 2 < t->npar)
					k = ansi8(t->par[i + 2] & 255), i += 2;
				else if (t->par[i + 1] == 2 && i + 4 < t->npar)
					k = pal8_near(min(t->par[i + 2], 255), min(t->par[i + 3], 255),
						      min(t->par[i + 4], 255)), i += 4;
				if (k >= 0)
					t->rv = p == 38 ? (t->rv & ~TA_FGM) | TA_FG(k) : (t->rv & ~TA_BGM) | TA_BG(k);
			}
#else
			else if ((p >= 31 && p <= 36) || (p >= 90 && p <= 97) || p == 38)
				t->attr |= 2;
			else if (p == 30 || p == 37 || p == 39)
				t->attr &= ~2;
			else if (p >= 41 && p <= 47)	/* (a background's color: reverse) */
				t->rv = 1;
			else if (p == 40 || p == 49)
				t->rv = 0;
#endif
		}
		break;
	case 'n':
		if (n == 6) {
			char buf[16], *p = buf;

			*p++ = 033;
			*p++ = '[';
			p = put_num(p, t->cy + 1, 0);
			*p++ = ';';
			p = put_num(p, t->cx + 1, 0);
			*p++ = 'R';
			write(t->fd, buf, p - buf);
		}
		break;
	}
	term_dirty(t, t->cy);
}

static void term_put(struct win *w, u8 c)
{
	struct term *t = w->data;

#ifdef NT_MORE
	/* (the screen's text changing under a selection: it goes) */
	if (t->sel_on && max(t->anchor, t->cur) / 128 >= t->sb_total)
		sel_clear(t);
#endif
	if (t->esc == 1) {
		t->esc = 0;
		switch (c) {
		case '[':
			t->esc = 2;
			t->npar = t->priv = 0;
			memset(t->par, 0, sizeof(t->par));
			break;
		case 'D': term_newline(w); break;			/* (index) */
		case 'E': t->cx = 0; term_newline(w); break;		/* (next line) */
		case 'M': term_rindex(t); break;			/* (reverse index) */
		case '7': t->sx = t->cx, t->sy = t->cy, t->sattr = t->attr, t->srv = t->rv; break;
		case '8':
			term_dirty(t, t->cy);
			t->cx = min(t->sx, t->cols - 1), t->cy = min(t->sy, t->rows - 1);
			t->attr = t->sattr, t->rv = t->srv, t->wrapnext = 0;
			term_dirty(t, t->cy);
			break;
		case 'c':						/* (reset) */
			term_modes_reset(t);
			memset(t->cell, ' ', sizeof(t->cell));
			memset(t->rev, 0, sizeof(t->rev));
			t->cx = t->cy = 0;
			t->dirty0 = 0;
			t->dirty1 = t->rows;
			break;
		case '(': case ')': case '#':				/* (a character set: its letter) */
			t->esc = 3;
			t->gsel = c == '(' ? 0 : c == ')' ? 1 : 2;
			break;
		}
		return;
	}
	if (t->esc == 3) {
		t->esc = 0;
		if (t->gsel < 2)	/* (ESC ( 0: line drawing; ESC ( B: ASCII) */
			t->gfx[t->gsel] = c == '0';
		return;
	}
	if (t->esc == 2) {
		if (c >= '0' && c <= '9') {
			if (!t->npar)
				t->npar = 1;
			t->par[t->npar - 1] = t->par[t->npar - 1] * 10 + c - '0';
		} else if (c == ';' || c == ':') {	/* (':' as 38:2:r:g:b's) */
			if (t->npar < NPAR)
				t->par[t->npar++] = 0;
			if (t->npar == 1)
				t->par[t->npar++] = 0;
		} else if (c == '?' || c == '>' || c == '=') {
			t->priv = 1;		/* (DEC's private modes: ?1, ?1049) */
		} else {
			t->esc = 0;
			term_csi(w, c);
		}
		return;
	}
	switch (c) {
	case 033: t->esc = 1; return;
	case '\r': term_dirty(t, t->cy); t->cx = 0; t->wrapnext = 0; return;
	case '\n': case 013: case 014: term_newline(w); return;
	case '\b': if (t->cx) t->cx--; t->wrapnext = 0; term_dirty(t, t->cy); return;
	case '\t': t->cx = min(t->cols - 1, (t->cx + 8) & ~7); t->wrapnext = 0; term_dirty(t, t->cy); return;
	case 7: term_bell(); return;
	case 016: t->so = 1; return;	/* (SO: G1's characters) */
	case 017: t->so = 0; return;	/* (SI: G0's) */
	}
	/* (DEC's line drawing -- boxes, htop's and mc's -- as ASCII's nearest) */
	if (t->gfx[t->so] && c >= 0x5f && c <= 0x7e) {
		/* (_ ` a..~: blank, diamond, checkerboard, controls' symbols, degree,
		 * plus-minus, the corners and crossings (+), the lines (- and |),
		 * less-equal, greater-equal, pi, not-equal, pound, middle dot) */
		static const char dec[] = " *#    o#  +++++-----++++|<>*!#.";

		c = dec[c - 0x5f];
	}
	if (c < ' ')
		return;
	/* (the last column written: the next character wraps -- VT102's -- not
	 * this one: a full-width line and then a newline, one line) */
	if (t->wrapnext) {
		t->wrapnext = 0;
		t->cx = 0;
		term_newline(w);
	}
	if (t->ins && t->cx < t->cols - 1) {
		memmove(&t->cell[t->cy][t->cx + 1], &t->cell[t->cy][t->cx], t->cols - t->cx - 1);
		memmove(&t->rev[t->cy][t->cx + 1], &t->rev[t->cy][t->cx], (t->cols - t->cx - 1) * sizeof(tattr));
	}
	/* (a byte past ASCII: 127, a blank -- bit 7 is bold's) */
	t->cell[t->cy][t->cx] = (c > 126 ? 127 : c) | (t->attr && c != ' ' ? 0x80 : 0);
	t->rev[t->cy][t->cx] = t->rv;
	term_dirty(t, t->cy);
	if (t->cx < t->cols - 1)
		t->cx++;
	else if (!t->noauto)
		t->wrapnext = 1;
}

static void term_key(struct win *w, const char *s, int n)
{
	struct term *t = w->data;

	if (t->view && nt_jump)
		term_view_to(w, 0);
	if (t->ckm) {		/* (application cursor keys, ?1h: the arrows as ESC O A) */
		char b[96];
		int i, k = 0;

		for (i = 0; i < n; i++) {
			if (k >= (int)sizeof(b) - 3) {
				write(t->fd, b, k);
				k = 0;
			}
			if (s[i] == 033 && i + 2 < n && s[i + 1] == '[' && strchr("ABCDHF", s[i + 2])) {
				b[k++] = 033;
				b[k++] = 'O';
				b[k++] = s[i + 2];
				i += 2;
			} else
				b[k++] = s[i];
		}
		write(t->fd, b, k);
		return;
	}
	write(t->fd, s, n);
}

/* ---- the mouse: the scroll bar, a selection ---- */

static void term_held(struct win *w)
{
	struct term *t = w->data;
	int k = t->sb_held;

	/* (-1, 1: a line back, on; -2, 2: a page) */
	term_view_to(w, t->view - (k == -1 || k == 1 ? k : k / 2 * (t->rows - 1)));
}

#ifdef NT_MORE
static int t_word(int c)
{
	return c > ' ' && !strchr("\"'`()[]{}<>|;,", c);
}

/* the position at (x, y) in the window: line * 128 + column */
static unsigned long term_pos(struct win *w, int x, int y)
{
	struct term *t = w->data;
	int d = max(0, min(t->rows - 1, y / TFH)), c = max(0, min(t->cols, (x + TFW / 2) / TFW));

	return d_line(t, d) * 128 + c;
}

/* p, moved to the start (end) of the word it's in */
static unsigned long word_edge(struct term *t, unsigned long p, int end)
{
	char buf[TCOLS];
	int c = p % 128;

	t_line(t, p / 128, buf);
	t_plain(buf, TCOLS);
	if (end) {
		while (c < t->cols && t_word((u8)buf[c]))
			c++;
	} else
		while (c > 0 && t_word((u8)buf[c - 1]))
			c--;
	return p - p % 128 + c;
}

static void sel_to(struct win *w, unsigned long p)
{
	struct term *t = w->data;

	sel_dirty(t);
	if (t->words) {
		unsigned long a = min(t->anchor, t->cur), b = max(t->anchor, t->cur);

		if (p < a) {
			t->anchor = b;
			t->cur = word_edge(t, p, 0);
		} else {
			t->anchor = a;
			t->cur = max(word_edge(t, p, 1), b);
		}
	} else
		t->cur = p;
	t->sel_on = t->anchor != t->cur;
	sel_dirty(t);
	term_flush(w);
}
#endif

static void term_click(struct win *w, int x, int y, int dbl)
{
	struct term *t = w->data;

	if (x >= w->w - TSBW) {		/* the scroll bar: held, it goes on */
		int ty = t_thumb(w);

		if (ty < 0)
			return;
		if (y < TSBW)
			t->sb_held = -1;
		else if (y >= w->h - TSBW)
			t->sb_held = 1;
		else if (y < ty)
			t->sb_held = -2;
		else if (y >= ty + TSBW)
			t->sb_held = 2;
		else {
			t->thumb_drag = 1;
			t->thumb_dy = y - ty;
			return;
		}
		term_held(w);
		t->held_at = now_ms() + 350;
		return;
	}
#ifdef NT_MORE
	sel_clear(t);
	t->anchor = t->cur = term_pos(w, x, y);
	t->words = dbl;
	if (dbl) {
		t->anchor = word_edge(t, t->cur, 0);
		t->cur = word_edge(t, t->cur, 1);
		t->sel_on = t->anchor != t->cur;
		sel_dirty(t);
	}
	t->sel_drag = 1;
	term_flush(w);
#endif
}

/* while the button's held: the scroll bar goes on, the thumb or the
 * selection follows the pointer (the view scrolls at the top and bottom) */
static void term_tick(struct win *w)
{
	struct term *t = w->data;

	if (!button) {
		t->sb_held = t->thumb_drag = 0;
#ifdef NT_MORE
		t->sel_drag = 0;
#endif
		return;
	}
	if (t->sb_held && now_ms() >= t->held_at) {
		term_held(w);
		t->held_at = now_ms() + 80;
	}
	if (t->thumb_drag && t->nsb) {
		int track = w->h - 2 * TSBW - TSBW, y = my - w->y - t->thumb_dy - TSBW;

		if (track > 0)
			term_view_to(w, t->nsb - (int)((long)max(0, min(y, track)) * t->nsb / track));
	}
#ifdef NT_MORE
	if (t->sel_drag) {
		int y = my - w->y;

		if (y < 0)
			term_view_to(w, t->view + 1);
		else if (y >= t->rows * TFH)
			term_view_to(w, t->view - 1);
		sel_to(w, term_pos(w, mx - w->x, y));
	}
#endif
}

static void term_up(struct win *w, int x, int y)
{
	struct term *t = w->data;

	t->sb_held = t->thumb_drag = 0;
#ifdef NT_MORE
	t->sel_drag = 0;
#endif
}

/* (the desktop's loop wakes for the tick only while the button's held) */
static int term_due(struct win *w)
{
	struct term *t = w->data;

#ifdef NT_MORE
	if (t->sel_drag)
		return 1;
#endif
	return t->sb_held || t->thumb_drag;
}

static void term_close(struct win *w)
{
	struct term *t = w->data;

	close(t->fd);
	if (t->pid > 0)
		kill(t->pid, SIGHUP);
#ifdef APPDISK
	/* (a running program keeps its file till it ends: safe now) */
	if (t->run[0])
		unlink(t->run);
#endif
	free(t->sb);
	free(t->alt);			/* (the main screen kept, the alternate's up) */
	free(t->altrev);
	free(t);
}

/* sized: as many cells as fit, the pty told (and so the shell) */
static void term_resized(struct win *w)
{
	struct term *t = w->data;
	struct winsize ws;

	t->cols = max(1, min(TCOLS, (w->w - TSBW) / TFW));
	t->rows = max(1, min(TROWS, w->h / TFH));
	if (t->cx >= t->cols)
		t->cx = t->cols - 1;
	if (t->cy >= t->rows)
		t->cy = t->rows - 1;
	t->thumb_drawn = -2;
	ws.ws_row = t->rows;
	ws.ws_col = t->cols;
	ws.ws_xpixel = ws.ws_ypixel = 0;
	ioctl(t->fd, TIOCSWINSZ, &ws);
}

static const struct win_ops term_ops;

/* (a terminal seen through: moved, it's drawn again, not its pixels) */
static int glass_win(struct win *w)
{
	return nt_glass && w->ops == &term_ops;
}

/* (the desktop behind changed: each terminal seen through drawn again) */
static void glass_redraw(void)
{
	int i;

	for (i = 0; nt_glass && i < nwins; i++)
		if (wins[i]->ops == &term_ops && !wins[i]->tile)
			win_redraw(wins[i]);
}

static const struct win_ops term_ops = { term_draw, term_key, term_close, term_click, term_tick,
					 term_resized, term_up };

#ifdef MMUMAC
#define NPTY	8
#else
#define NPTY	4
#endif

/* the most rows and columns a terminal can have on this screen (under the
 * menu bar and the Dock, if it's shown) */
static int nt_max_rows(void) { return min(TROWS, (SH - MBH - TOP - CYGROW - 2 - (DOCK_SHOWN ? DK_H : 0)) / TFH); }
static int nt_max_cols(void) { return min(TCOLS, (SW - 2 - TSBW) / TFW); }

/* a terminal: the shell, or (cmd) a command, under title */
static void new_terminal_cmd(const char *cmd, const char *title)
{
	static const char *const pty[] = { "/dev/ptyp0", "/dev/ptyp1", "/dev/ptyp2", "/dev/ptyp3",
					   "/dev/ptyp4", "/dev/ptyp5", "/dev/ptyp6", "/dev/ptyp7" };
	static const char *const tty[] = { "/dev/ttyp0", "/dev/ttyp1", "/dev/ttyp2", "/dev/ttyp3",
					   "/dev/ttyp4", "/dev/ttyp5", "/dev/ttyp6", "/dev/ttyp7" };
	struct win *w;
	struct term *t;
	int i, fd = -1;

#ifdef APPDISK
	pfc_free_unused(NULL);	/* (a shell's programs need the room more) */
#endif

	for (i = 0; i < NPTY && fd < 0; i++)
		fd = open(pty[i], O_RDWR | O_NONBLOCK);
	if (fd < 0) {
		alert("No more terminals can be opened.\nClose one first.", "OK", NULL, NULL);
		return;
	}
	i--;
	/* 64 by 20 to start, as the Plus desktop's */
	w = new_win(min(64, nt_max_cols()) * TFW + TSBW, min(20, nt_max_rows()) * TFH, title ? title : "NugTerm",
		    &term_ops);
	t = calloc(1, sizeof(*t));
	if (!w || !t) {
		close(fd);
		free(w);
		free(t);
		return;
	}
	w->icon = I_COUNT + WMI_TERMINAL;
	memset(t->cell, ' ', sizeof(t->cell));
	t->bot = -1;			/* (the scrolling region: the whole screen) */
	t->fd = fd;
	t->dirty0 = t->d0 = TROWS;
	t->sb = malloc(SBSIZE);		/* (none, if there's no room: no scrollback) */
	t->thumb_drawn = -2;
#ifdef NT_MORE
	t->serial = ++nt_serial;
#endif
#ifdef APPDISK
	if (term_run)
		strncpy(t->run, term_run, sizeof(t->run) - 1);
	term_run = NULL;
#endif
	w->data = t;
	w->flags = WF_GROW;
	w->minw = 20 * TFW + TSBW;
	w->minh = 4 * TFH;
	term_resized(w);
	t->pid = vfork();
	if (t->pid == 0) {
		int s;

		setsid();
		s = open(tty[i], O_RDWR);
		if (s >= 0) {
			ioctl(s, TIOCSCTTY, 0);
			dup2(s, 0);
			dup2(s, 1);
			dup2(s, 2);
			if (s > 2)
				close(s);
		}
		if (cmd)
			execl("/bin/sh", "sh", "-c", cmd, (char *)0);
		else
			execl("/bin/sh", "-sh", (char *)0);
		_exit(127);
	}
	center_new(w);
	win_add(w);
}

static void new_terminal(void)
{
	new_terminal_cmd(NULL, NULL);
}

/* a command run in a terminal, which waits for Return before it closes */
static void run_in_terminal(const char *what, const char *path, const char *title)
{
	char cmd[180];

	strcpy(cmd, what);
	strcat(cmd, "'");			/* (quoted: a name with a space) */
	strncat(cmd, path, 100);
	strcat(cmd, "'; echo; echo '(press Return)'; read x");
	new_terminal_cmd(cmd, title);
}

/* a /proc file, into a buffer of its own (malloc'd, at its first: the
 * desktop's data and bss are at the limit of a 32 KB block, and a shell
 * started beside it needs that block size) */
#define PBUF	512
static char *pbuf;

static char *slurp(const char *path)
{
	static char none[1];
	int fd, n = 0;

	if (!pbuf && !(pbuf = malloc(PBUF)))
		return none;
	if ((fd = open(path, O_RDONLY)) >= 0) {
		n = read(fd, pbuf, PBUF - 1);
		close(fd);
	}
	pbuf[n > 0 ? n : 0] = 0;
	return pbuf;
}

static unsigned long pnum(char **p)
{
	unsigned long n = 0;

	while (**p == ' ' || **p == '\t')
		(*p)++;
	while (**p >= '0' && **p <= '9')
		n = n * 10 + *(*p)++ - '0';
	return n;
}

#ifdef MACPLUS
static unsigned long hexnum(const char *p)
{
	unsigned long n = 0;

	for (;; p++) {
		int d = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : -1;

		if (d < 0)
			return n;
		n = n * 16 + d;
	}
}
#endif

/* "123.45" as hundredths */
static unsigned long hundredths(char **p)
{
	unsigned long n = pnum(p) * 100;

	if (**p == '.') {
		(*p)++;
		if (**p >= '0' && **p <= '9')
			n += (*(*p)++ - '0') * 10;
		if (**p >= '0' && **p <= '9')
			n += *(*p)++ - '0';
	}
	return n;
}

/* ---- About Nugget Linux ---- */

#define ABOUT_LINES	9
#define ABOUT_TX	(16 + 64 + 18)

struct about {
	char lines[ABOUT_LINES][60];
	int held;
};

static void about_draw(struct win *w, struct rect r)
{
	struct about *a = w->data;
	int i, bx = w->x + w->w - 16 - BW, by = w->y + w->h - 30;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	blit(w->x + 16, w->y + 14, 64, 64, about_logo, P_SET);
	for (i = 0; i < ABOUT_LINES; i++)
		text(w->x + ABOUT_TX, w->y + 14 + i * (font_h + 2), a->lines[i], BLACK);
	if (a->held)
		fill(bx, by, bx + BW, by + BH, BLACK);
	else
		rect(bx, by, BW, BH, BLACK);
	rect(bx - 2, by - 2, BW + 4, BH + 4, BLACK);
	text(bx + (BW - str_w("OK")) / 2, by + (BH - font_h) / 2, "OK", a->held ? WHITE : BLACK);
}

static int about_on_ok(struct win *w, int x, int y)
{
	return x >= w->w - 16 - BW && x < w->w - 16 && y >= w->h - 30 && y < w->h - 30 + BH;
}

static void about_click(struct win *w, int x, int y, int dbl)
{
	struct about *a = w->data;

	if (about_on_ok(w, x, y)) {
		a->held = 1;
		/* (the button only: the whole window drawn again looked like a
		 * flash just before it went) */
		win_redraw_r(w, R(w->w - 16 - BW - 4, w->h - 34, w->w - 12, w->h - 26 + BH));
	}
}

static void about_up(struct win *w, int x, int y)
{
	struct about *a = w->data;

	if (!a->held)
		return;
	a->held = 0;
	if (about_on_ok(w, x - w->x, y - w->y))
		win_close(w);
	else
		win_redraw_r(w, R(w->w - 16 - BW - 4, w->h - 34, w->w - 12, w->h - 26 + BH));
}

static void about_key(struct win *w, const char *s, int n)
{
	/* Return, Esc, Command-W, -Q */
	if (n == 1 && (s[0] == '\r' || s[0] == '\n' || s[0] == 033 || s[0] == 'W' - '@' ||
		       s[0] == 'Q' - '@'))
		win_close(w);
}

static const struct win_ops about_ops = { about_draw, about_key, plain_close, about_click,
					  NULL, NULL, about_up };

static void about(void)
{
	struct about *a = calloc(1, sizeof(*a));
	struct utsname u;
	struct sysinfo si;
	unsigned long total = 0, avail = 0, ram = 0, secs;
	struct win *w;
	char *p, *q;
	int i, W = 360;

	if (!a)
		return;
	p = slurp("/proc/meminfo");
	for (; *p; p++) {
		if (!strncmp(p, "MemTotal:", 9)) {
			p += 9;
			total = pnum(&p);
		} else if (!strncmp(p, "MemAvailable:", 13)) {
			p += 13;
			avail = pnum(&p);
		}
	}
#ifdef MACPLUS
	/* the RAM fitted: the screen is 0x5900 below its top on the Plus */
	p = strstr(slurp("/proc/iomem"), "macplusfb");
	if (p) {
		while (p > pbuf && p[-1] != '\n')
			p--;
		while (*p == ' ')
			p++;
		ram = (hexnum(p) + 0x5900) / 1024;
	}
#ifdef __powerpc__
	strcpy(a->lines[0], "Nugget Linux PPC 0.6");
#else
	strcpy(a->lines[0], "Nugget Linux 68K 0.6");
#endif
#ifdef NEXT
	ram = total;
	strcpy(a->lines[3], nx_color ? "Computer: NeXTstation Color, Motorola 68040 at 25 MHz" :
	       "Computer: NeXTstation, Motorola 68040 at 25 MHz");
	strcpy(a->lines[4], nx_color ? "Screen: 1120 x 832, 4096 colors" : "Screen: 1120 x 832, 4 grays");
#else
	p = put_str(a->lines[3], "Computer: ");
#ifdef __powerpc__
	{	/* (the card's: /proc/cpuinfo's "cpu" and "clock" lines --
		 * "601", "66.000000MHz") */
		const char *c = slurp("/proc/cpuinfo"), *k = strstr(c, "clock");

		p = put_str(p, "Macintosh Color Classic, PowerPC ");
		p = put_str(p, strstr(c, "601") ? "601" : "card");
		if (k && (k = strchr(k, ':'))) {
			for (k++; *k == ' ' || *k == '\t'; k++)
				;
			if (*k >= '1' && *k <= '9') {
				p = put_str(p, " at ");
				while (*k >= '0' && *k <= '9')
					*p++ = *k++;
				put_str(p, " MHz");
			}
		}
	}
#else
	p = put_str(p, mac_model());
#endif
#ifdef SE30
#ifndef __powerpc__
	{	/* (the 68030's or the 68040's: /proc/cpuinfo's "CPU:" line) */
		const char *c = strstr(slurp("/proc/cpuinfo"), "CPU:");

		put_str(p, c && strstr(c, "68040") && strstr(c, "68040") < strchr(c, '\n') ?
			", Motorola 68040" : ", Motorola 68030");
	}
#endif
	ram = total;
	p = put_str(a->lines[4], "Screen: ");
	p = put_num(p, SW, 0);
	p = put_str(p, " x ");
	p = put_num(p, SH, 0);
#ifdef COLOR8
	put_str(p, ", 256 colors");
#else
	put_str(p, ", black and white");
#endif
#else
	put_str(p, ", Motorola 68000 at 7.83 MHz");
	strcpy(a->lines[4], "Screen: 512 x 342, black and white");
#endif
#endif
#else
#ifdef AMIGA
	ram = 3072;
	strcpy(a->lines[0], "Amiget Linux, based on Nugget Linux 68K 0.6");
	strcpy(a->lines[3], "Computer: Commodore Amiga 500, Motorola 68000");
	p = put_str(a->lines[4], "Screen: 640 x ");
	p = put_num(p, SH, 0);
	put_str(p, ", Kickstart's Topaz");
#else
	ram = 2048;
	strcpy(a->lines[0], "Nugget Linux on the Apple Lisa");
	strcpy(a->lines[3], "Computer: Apple Lisa 2/10, Motorola 68000 at 5 MHz");
	strcpy(a->lines[4], "Screen: 720 x 364, black and white");
#endif
#endif
	strcpy(a->lines[1], "Developed by Sean Malseed (Action Retro)");
	p = put_str(a->lines[5], "Memory: ");
	if (ram >= 1024) {
		p = put_num(p, ram / 1024, 0);
		p = put_str(p, ram % 1024 >= 512 ? ".5 MB, " : " MB, ");
	}
	p = put_num(p, total, 0);
	p = put_str(p, " KB for programs, ");
	p = put_num(p, avail, 0);
	put_str(p, " KB free");
	p = put_str(a->lines[6], "System: Linux ");
	if (!uname(&u)) {
		q = u.release;
		while (*q && *q != '-')
			*p++ = *q++;
		*p = 0;
	}
#ifdef MACPLUS
#ifdef NEXT
	put_str(p, ", BusyBox");
#elif defined(__powerpc__)
	put_str(p, " with the 601's MMU, BusyBox");
#elif defined(SE30)
	{	/* (the 68030's or the 68040's) */
		const char *c = strstr(slurp("/proc/cpuinfo"), "MMU:");

		put_str(p, c && strstr(c, "68040") && strstr(c, "68040") < strchr(c, '\n') ?
			" with the 68040's MMU, BusyBox" : " with the 68030's MMU, BusyBox");
	}
#else
	put_str(p, " without an MMU, BusyBox");
#endif
#else
#ifdef AMIGA
	put_str(p, " without an MMU, BusyBox");
#else
	put_str(p, " with the Lisa's MMU, BusyBox");
#endif
#endif
	strcpy(a->lines[7], "Desktop: Nugget Advanced Desktop System (NADS)");
	sysinfo(&si);
	secs = si.uptime;
	p = put_str(a->lines[8], "Running for ");
	if (secs < 60) {
		p = put_num(p, secs, 0);
		put_str(p, " seconds");
	} else if (secs < 3600) {
		p = put_num(p, secs / 60, 0);
		put_str(p, secs < 120 ? " minute" : " minutes");
	} else {
		p = put_num(p, secs / 3600, 0);
		p = put_str(p, secs < 7200 ? " hour, " : " hours, ");
		p = put_num(p, secs / 60 % 60, 0);
		put_str(p, secs / 60 % 60 == 1 ? " minute" : " minutes");
	}
	for (i = 0; i < ABOUT_LINES; i++)
		if (ABOUT_TX + str_w(a->lines[i]) + 16 > W)
			W = ABOUT_TX + str_w(a->lines[i]) + 16;
#ifdef AMIGA
	if (W > 600)
		W = 600;
#else
	if (W > 500)
		W = 500;
#endif
	w = new_win(W, 14 + ABOUT_LINES * (font_h + 2) + 46, "About", &about_ops);
	if (!w) {
		free(a);
		return;
	}
	w->data = a;
	center(w);
	win_add(w);
}

/* the kernel takes any run of free pages for a program (its FreeRun, in
 * /proc/meminfo: Nugget's Plus kernels), not only an aligned power of two */
static int free_runs = -1;		/* (-1: not looked yet) */

/* FreeRun, in bytes; -1 if the kernel hasn't one (meminfo's longer than
 * slurp's buffer) */
static long free_run(void)
{
	char b[1600], *p;
	int fd = open("/proc/meminfo", O_RDONLY), n = 0;

	if (fd >= 0) {
		n = read(fd, b, sizeof(b) - 1);
		close(fd);
	}
	b[n > 0 ? n : 0] = 0;
	p = strstr(b, "FreeRun:");
	free_runs = p != NULL;
	if (!p)
		return -1;
	p += 8;
	return pnum(&p) * 1024;
}

/* the largest free piece of memory, in bytes: the longest run of free
 * pages (FreeRun), else the biggest block (/proc/buddyinfo: how many of
 * each size, 4 KB, 8 KB ... 4 MB, are free) */
static unsigned long block_largest(void)
{
	long r = free_run();
	char *p;
	unsigned long b = 0;
	int k;

	if (r >= 0)
		return r;
	p = strstr(slurp("/proc/buddyinfo"), "DMA");
	if (p) {
		p += 3;
		for (k = 0; k < 11; k++)
			if (pnum(&p))
				b = 4096UL << k;
	}
	return b;
}

/* ---- NugMon: the CPU, memory, the largest free piece ---- */

#define MON_W	80
#define GW	(MON_W - 8)
#define GH	24
#define MON_MS	2000

struct mon {
	u8 hist[GW];			/* CPU %, oldest first */
	int cpu;
	unsigned long free_k, total_k, block_k, swap_k;
	unsigned long last_up, last_idle;
	long long at;
};

static void mon_sample(struct mon *m)
{
	struct sysinfo si;
	char *p = slurp("/proc/uptime");
	unsigned long up = hundredths(&p), idle = hundredths(&p);

	if (m->last_up && up > m->last_up) {
		unsigned long du = up - m->last_up, di = idle - m->last_idle;

		m->cpu = di >= du ? 0 : 100 - (int)(di * 100 / du);
	}
	memmove(m->hist, m->hist + 1, GW - 1);
	m->hist[GW - 1] = m->cpu;
	m->last_up = up;
	m->last_idle = idle;
	if (!sysinfo(&si)) {
		m->free_k = si.freeram * si.mem_unit / 1024;
		m->total_k = si.totalram * si.mem_unit / 1024;
	}
	m->block_k = block_largest() / 1024;
#if !defined(MACPLUS) && !defined(AMIGA)
	p = slurp("/proc/lisaswap");	/* (KB out on the ProFile) */
	m->swap_k = pnum(&p);
#endif
}

/* the last w samples, h high, at x, y */
static void mon_graph(struct mon *m, int x, int y, int w, int h)
{
	int i;

	/* each column: its white, then its black (no white over it all first) */
	for (i = 0; i < w; i++) {
		int n = (m->hist[GW - w + i] * h + 50) / 100;

		fill(x + i, y, x + i + 1, y + h - n, WHITE);
		if (n)
			fill(x + i, y + h - n, x + i + 1, y + h, BLACK);
	}
}

static void mon_line(int x, int y, const char *label, unsigned long v, const char *unit)
{
	char s[24], *p = put_str(s, label);

	p = put_num(p, v, 0);
	put_str(p, unit);
	ftext(x, y, s, strlen(s));		/* (its cells white behind it) */
	fill(x + strlen(s) * FW, y, x + MON_W - 8, y + FH, WHITE);
}

static void mon_draw(struct win *w, struct rect r)
{
	struct mon *m = w->data;
	int x = w->x, y = w->y + 3, bw;

	if (!live_update)
		fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	mon_line(x + 4, y, "CPU ", m->cpu, "%");
	y += FH;
	rect(x + 3, y - 1, GW + 2, GH + 2, BLACK);
	mon_graph(m, x + 4, y, GW, GH);
	y += GH + 4;
	mon_line(x + 4, y, "Free ", m->free_k, "K");
	y += FH;
	bw = m->total_k ? (int)((long)(MON_W - 10) * (m->total_k - m->free_k) / m->total_k) : 0;
	rect(x + 4, y, MON_W - 8, 8, BLACK);
	fill(x + 5, y + 1, x + 5 + bw, y + 7, BLACK);
	fill(x + 5 + bw, y + 1, x + MON_W - 5, y + 7, WHITE);
	y += 11;
	mon_line(x + 4, y, "Block ", m->block_k, "K");
#if !defined(MACPLUS) && !defined(AMIGA)
	y += FH;
	mon_line(x + 4, y, "Swap ", m->swap_k, "K");
#endif
}

/* minimized: its tile's live, the graph and the CPU's share */
static void mon_tile(struct win *w, int x, int y)
{
	struct mon *m = w->data;
	char s[12], *p = put_num(put_str(s, "CPU "), m->cpu > 100 ? 100 : m->cpu, 0);
	int tw;

	*p++ = '%';
	*p = 0;
	if (!live_update) {
		fill(x + 1, y + 1, x + 50, y + 50, WHITE);
		rect(x + 5, y + 4, 42, 27, BLACK);
	}
	mon_graph(m, x + 6, y + 5, 40, 25);
	tw = strlen(s) * FW;
	/* the label, and white either side of it (it may be shorter now) */
	fill(x + 1, y + 35, x + (51 - tw) / 2, y + 35 + FH, WHITE);
	ftext(x + (51 - tw) / 2, y + 35, s, strlen(s));
	fill(x + (51 - tw) / 2 + tw, y + 35, x + 50, y + 35 + FH, WHITE);
}

static void mon_tick(struct win *w)
{
	struct mon *m = w->data;

	if (loop_ms - m->at < MON_MS)
		return;
	m->at = loop_ms;
	mon_sample(m);
	live_redraw(w);
}

static const struct win_ops mon_ops = { mon_draw, NULL, plain_close, NULL, mon_tick,
					NULL, NULL, mon_tile,
	.app = "NugMon" };

static void nugmon(void)
{
#if defined(MACPLUS) || defined(AMIGA)
	struct win *w = new_win(MON_W, 3 + FH + GH + 4 + FH + 11 + FH + 3, "NugMon", &mon_ops);
#else
	struct win *w = new_win(MON_W, 3 + FH + GH + 4 + FH + 11 + 2 * FH + 3, "NugMon", &mon_ops);
#endif
	struct mon *m = calloc(1, sizeof(*m));

	if (!w || !m) {
		free(w);
		free(m);
		return;
	}
	mon_sample(m);
	m->at = now_ms();
	w->data = m;
	w->flags = WF_LIVE | WF_LIVEALL;
	/* the top left, a little in from the corner */
	w->x = 8;
	w->y = MBH + 6 + TOP;
	win_add(w);
}

/* ---- Eyes: two eyes that follow the pointer ---- */

#define EYES_MS	150		/* (the windows that tick: looked at so often) */
#define EYES_GAP 33		/* (Eyes: the pupils moved at most each other blank,
				 * by the blanks' count -- as the games time things:
				 * the clock's 40 ms steps, and 150 ms, were jerky) */
static int eyes_pend;		/* (the pointer moved, the pupils not yet: look soon) */
#define EGAP	4
#define MAXEH	40

struct eyepair {
	int ew, eh, ring, pr;		/* an eye's size, its outline, the pupil */
	int x0, y0, gap;		/* the first eye from the corner, the gap */
	int px[2], py[2];		/* the pupils, from the eyes' centers */
	u16 white[MAXEH * 2];		/* an eye without its pupil */
};

struct eyes {
	struct eyepair big, small;
	int lmx, lmy;
	int dsig;			/* (in the Dock: where its pupils were drawn) */
	long long at;
};

static void eye_dot(u16 *b, int x, int y)
{
	b[y * 2 + (x >> 4)] |= 0x8000 >> (x & 15);
}

static int inside(long x2, long y2, long a2, long b2)
{
	return x2 * x2 * b2 * b2 + y2 * y2 * a2 * a2 <= a2 * a2 * b2 * b2;
}

static void make_eye(struct eyepair *e)
{
	int x, y;

	memset(e->white, 0, sizeof(e->white));
	for (y = 0; y < e->eh; y++)
		for (x = 0; x < e->ew; x++) {
			int x2 = 2 * x + 1 - e->ew, y2 = 2 * y + 1 - e->eh;

			if (inside(x2, y2, e->ew, e->eh) &&
			    !inside(x2, y2, e->ew - 2 * e->ring, e->eh - 2 * e->ring))
				eye_dot(e->white, x, y);
		}
	e->px[0] = e->px[1] = 99;
}

/* where eye i's pupil goes, the pair at sx, sy: toward the pointer */
static void aim(struct eyepair *e, int sx, int sy, int i, int *ox, int *oy)
{
	int cx = sx + e->x0 + i * (e->ew + e->gap) + e->ew / 2, cy = sy + e->y0 + e->eh / 2;
	long dx = mx - cx, dy = my - cy;
	long ra = e->ew / 2 - e->ring - e->pr - 1, rb = e->eh / 2 - e->ring - e->pr - 1;
	long k = dx * dx * rb * rb + dy * dy * ra * ra;

	if (k <= ra * ra * rb * rb) {
		*ox = dx;
		*oy = dy;
	} else {
		k = isqrt(k);
		*ox = dx * ra * rb / k;
		*oy = dy * ra * rb / k;
	}
}

static void draw_eyes(struct eyepair *e, int sx, int sy)
{
	u16 bits[MAXEH * 2];
	int i, x, y;

	for (i = 0; i < 2; i++) {
		int cx = e->ew / 2 + e->px[i], cy = e->eh / 2 + e->py[i];

		memcpy(bits, e->white, sizeof(bits));
		for (y = -e->pr; y <= e->pr; y++)
			for (x = -e->pr; x <= e->pr; x++)
				if (x * x + y * y <= e->pr * e->pr + 1 && cx + x >= 0 && cx + x < 32 &&
				    cy + y >= 0 && cy + y < e->eh)
					eye_dot(bits, cx + x, cy + y);
		/* (its rows two words, whatever its width) */
		blit_s(sx + e->x0 + i * (e->ew + e->gap), sy + e->y0, e->ew, e->eh, bits, 2, P_COPY);
	}
}

/* the pupils aimed again: did they move? */
static int eyes_aim(struct eyepair *e, int sx, int sy)
{
	int i, nx, ny, moved = 0;

	for (i = 0; i < 2; i++) {
		aim(e, sx, sy, i, &nx, &ny);
		if (nx != e->px[i] || ny != e->py[i]) {
			e->px[i] = nx;
			e->py[i] = ny;
			moved = 1;
		}
	}
	return moved;
}

static void eyes_draw(struct win *w, struct rect r)
{
	struct eyes *e = w->data;

	if (!live_update)
		fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	eyes_aim(&e->big, w->x, w->y);
	draw_eyes(&e->big, w->x, w->y);
}

static void eyes_tile(struct win *w, int x, int y)
{
	struct eyes *e = w->data;

	if (!live_update)
		fill(x + 1, y + 1, x + 50, y + 34, WHITE);
	eyes_aim(&e->small, x, y);
	draw_eyes(&e->small, x, y);
}

#ifdef COLOR8
/*
 * Eyes minimized into the Dock: still looking, the pair drawn into its
 * square b (each eye as tall as it can, a ring, a pupil), in the clip if
 * draw; where its pupils are, as a number (moved: another)
 */
static int eyes_dock(struct win *w, struct rect b, int draw)
{
	struct eyes *e = w->data;
	int s = b.x1 - b.x0, ew = (s - 3) / 2, eh = s * 7 / 8, ring = s >= 44 ? 2 : 1;
	int pr = max(2, s / 11), i, sig = 0, x, y;

	for (i = 0; i < 2; i++) {
		int ex = b.x0 + 1 + i * (ew + 1), ey = b.y0 + (s - eh) / 2;
		long dx = mx - (ex + ew / 2), dy = my - (ey + eh / 2);
		long ra = ew / 2 - ring - pr, rb = eh / 2 - ring - pr, k = dx * dx * rb * rb + dy * dy * ra * ra;
		int ox, oy;

		if (ra < 1 || rb < 1)
			ox = oy = 0;
		else if (k <= ra * ra * rb * rb)
			ox = dx, oy = dy;
		else {
			k = isqrt(k);
			ox = dx * ra * rb / k;
			oy = dy * ra * rb / k;
		}
		sig = sig * 4096 + (ox + 32) * 64 + (oy + 32);
		if (!draw)
			continue;
		for (y = 0; y < eh; y++)
			for (x = 0; x < ew; x++) {
				int x2 = 2 * x + 1 - ew, y2 = 2 * y + 1 - eh, px = x - ew / 2 - ox, py = y - eh / 2 - oy;

				if (!inside(x2, y2, ew, eh))
					continue;
				cpx(ex + x, ey + y, !inside(x2, y2, ew - 2 * ring, eh - 2 * ring) ||
				    px * px + py * py <= pr * pr + 1 ? C_BLACK : C_WHITE);
			}
	}
	if (draw)
		e->dsig = sig;
	return sig;
}
#endif

static void eyes_tick(struct win *w)
{
	struct eyes *e = w->data;
	struct rect t;

	long long now;

	if (mx == e->lmx && my == e->lmy)
		return;
	now = blank_ms();
	if (now - e->at < EYES_GAP && now >= e->at) {
		eyes_pend = 1;		/* (the main loop's wait: short, till then) */
		return;
	}
	e->lmx = mx;
	e->lmy = my;
	e->at = now;
	if (w->tile) {
#ifdef COLOR8
		if (DOCK_SHOWN) {	/* (in the Dock: drawn again there, when they'd move) */
			struct rect b = dk_win_rect(w);

			if (eyes_dock(w, b, 0) != e->dsig)
				repaint(b);
			return;
		}
#endif
		t = tile_rect(w->tile - 1);
		if (eyes_aim(&e->small, t.x0, t.y0))
			live_redraw(w);
	} else if (eyes_aim(&e->big, w->x, w->y))
		live_redraw(w);
}

static const struct win_ops eyes_ops = { eyes_draw, NULL, plain_close, NULL, eyes_tick,
					 NULL, NULL, eyes_tile,
	.app = "Eyes" };

static void eyes(void)
{
	struct win *w = new_win(2 * 30 + 3 * EGAP, 40 + 2 * EGAP, "Eyes", &eyes_ops);
	struct eyes *e = calloc(1, sizeof(*e));
	static const struct eyepair big = { 30, 40, 2, 5, EGAP, EGAP, EGAP };
	static const struct eyepair small = { 15, 22, 1, 2, 10, 5, 2 };

	if (!w || !e) {
		free(w);
		free(e);
		return;
	}
	e->big = big;
	e->small = small;
	make_eye(&e->big);
	make_eye(&e->small);
	e->lmx = -1;
	w->data = e;
	w->flags = WF_LIVE;
	place(w);
	win_add(w);
}

/* ---- folders: a directory's files, as icons ---- */

/* (a name on two lines, in every build -- the single disk's too) */
#ifdef AMIGA
#define CELLW	104		/* (Topaz: 8 a character) */
#else
#define CELLW	84		/* ("Applications" and more on a line) */
#endif
#define CELLH	66
#define SBW	16

enum { K_FOLDER, K_APP, K_TEXT, K_FILE, K_MACAPP, K_SHORT };	/* (K_SHORT: a shortcut in the Trash) */
/*
 * A listing's line (e, kind, type, creator, size, name) one of our apps on
 * a disk: the ProFile's programs; on the Plus an application of ours by its
 * creator, NUGL (a Mac application, MacPaint's say, is a file there: Linux
 * can't run it)
 */
#ifdef PROFILE
#define nug_app_line(a, k)	((k)[0] == 'a')
#elif defined(MACDISK)		/* (hfsd's listings: none on the single disk) */
static const char *field(const char *a, int i, char *out, int n);
static int nug_app_line(const char *a, const char *k)
{
	char c[8];

	return k[0] == 'a' && !strcmp(field(a, 3, c, sizeof(c)), "NUGL");
}
#endif

struct item {
	char name[32];
	char label[16], label2[16];	/* as shown: cut to fit its cell (two lines) */
	u8 kind;
	u8 vol;				/* its disk (the Trash's window: each its own) */
	u8 sicon;			/* (K_SHORT: the icon of what it opens) */
	u8 picked;			/* (one of several selected: Shift, or a box drawn) */
	long size;			/* (-1: a folder's, or not known) */
};

struct folder {
	int vol;			/* its disk: dicons[vol] */
	char path[120];			/* Unix "/tmp/x", or Mac "Disk:Folder" */
	struct item *items;
	int n, cap, scroll, sel;	/* scroll: in pixels */
	int serial, loading;		/* (a Mac folder's listing, as it comes) */
	int hl;				/* shown taking a drop */
	u8 list, sortby;		/* (FINDER) a list, not icons; by name, size, kind */
	short px, py, pw, ph;		/* (where it was, pw not 0: the desktop started again) */
};
static short next_place[4];		/* (folder_open's next: where it was; [2] 0 none) */

static int is_mac(int vol) { return vol == 2 || vol == 3; }

static int is_text(const char *path, const struct stat *st)
{
	char buf[256];
	int fd, n, i;
	const char *dot = strrchr(path, '.');

	if (dot && (!strcmp(dot, ".txt") || !strcmp(dot, ".c") || !strcmp(dot, ".h") ||
		    !strcmp(dot, ".sh") || !strcmp(dot, ".md")))
		return 1;
	if (st->st_size == 0)
		return 1;
	if ((fd = open(path, O_RDONLY | O_NONBLOCK)) < 0)
		return 0;
	n = read(fd, buf, sizeof(buf));
	close(fd);
	for (i = 0; i < n; i++)
		if (!buf[i])
			return 0;
	return n >= 0;
}

static void make_label(struct item *it)
{
	wrap2(it->name, CELLW - LABEL_IN, it->label, it->label2);
}

static void child(char *out, const char *dir, const char *name)
{
	strcpy(out, dir);
	if (strcmp(dir, "/"))
		strcat(out, "/");
	strncat(out, name, 60);
}

/* a name in a folder of volume vol: Unix's /, the Mac's : */
static void child_of(int vol, char *out, const char *dir, const char *name)
{
	int l;

	if (!is_mac(vol)) {
		child(out, dir, name);
		return;
	}
	strcpy(out, dir);
	l = strlen(out);
	if (l && out[l - 1] != ':')
		strcat(out, ":");
	strncat(out, name, 40);
}

static struct item *add_item(struct folder *f, const char *name, int kind)
{
	struct item *it;

	if (f->n == f->cap) {
		int nc = f->cap ? f->cap * 2 : 32;
		struct item *ni = realloc(f->items, nc * sizeof(*ni));

		if (!ni)
			return NULL;
		f->items = ni;
		f->cap = nc;
	}
	it = &f->items[f->n++];
	memset(it, 0, sizeof(*it));
	strncpy(it->name, name, sizeof(it->name) - 1);
	it->kind = kind;
	it->size = -1;
	it->vol = f->vol;
	make_label(it);
	return it;
}

/* a package for Packages (nugpkg's): NAME_VERSION.nugpkg */
static int is_pkg(const char *name)
{
	int n = strlen(name);

	return n > 7 && !strcmp(name + n - 7, ".nugpkg");
}

#ifdef FINDER
static const char *kind_name(const struct item *it)
{
	return it->kind == K_FOLDER ? "folder" : it->kind == K_APP || it->kind == K_MACAPP ?
	       "application" : it->kind == K_TEXT ? "text" : it->kind == K_SHORT ? "shortcut" :
	       is_pkg(it->name) ? "package" : "document";
}
#endif

/* a before b? (by name; or as the View menu says) */
static int item_after(struct folder *f, const struct item *a, const struct item *b)
{
#ifdef FINDER
	if (f->sortby == 1 && a->size != b->size)	/* the biggest first, folders last */
		return a->size < b->size;
	if (f->sortby == 2) {
		int k = strcmp(kind_name(a), kind_name(b));

		if (k)
			return k > 0;
	}
#endif
	return strcasecmp(a->name, b->name) > 0;
}

static void sort_items(struct folder *f)
{
	int i, j;

	for (i = 1; i < f->n; i++)		/* by name, as the Mac's */
		for (j = i; j > 0 && item_after(f, &f->items[j - 1], &f->items[j]); j--) {
			struct item t = f->items[j];

			f->items[j] = f->items[j - 1];
			f->items[j - 1] = t;
		}
}

static void mac_list(struct folder *f);

#ifdef FINDER
static void trash_load(struct folder *f);
#endif

static void folder_load(struct folder *f)
{
	DIR *d;
	struct dirent *de;
	struct stat st;
	char full[170];
	int bindir = !strcmp(f->path, "/bin") || !strcmp(f->path, "/sbin") ||
		     !strcmp(f->path, "/usr/bin") || !strcmp(f->path, "/usr/sbin") ||
		     !strcmp(f->path, "/apps");

	f->n = 0;
#ifdef FINDER
	if (f->vol == TRASH) {		/* the Trash: the RAM disk's, then the ProFile's */
		trash_load(f);
		return;
	}
#endif
	if (is_mac(f->vol)) {
		mac_list(f);
		return;
	}
	if (!(d = opendir(f->path)))
		return;
	while ((de = readdir(d))) {
		int kind;

		if (de->d_name[0] == '.')
			continue;
		if (de->d_type == DT_DIR)
			kind = K_FOLDER;
		else if (de->d_type == DT_LNK && bindir)
			kind = K_APP;
		else {
			child(full, f->path, de->d_name);
			if (stat(full, &st) < 0)
				continue;
			if (S_ISDIR(st.st_mode))
				kind = K_FOLDER;
			else if (!S_ISREG(st.st_mode))
				kind = K_FILE;
			else if (st.st_mode & 0111)
				kind = K_APP;
			else
				kind = is_text(full, &st) ? K_TEXT : K_FILE;
		}
		if (!add_item(f, de->d_name, kind))
			break;
		if (kind != K_FOLDER) {		/* (its size, for a list) */
			child(full, f->path, de->d_name);
			f->items[f->n - 1].size = stat(full, &st) == 0 ? st.st_size : -1;
		}
	}
	closedir(d);
	sort_items(f);
}

static int cols_of(struct win *w)
{
	int c = (w->w - SBW) / CELLW;

	return c < 1 ? 1 : c;
}

#ifdef FINDER
#ifdef AMIGA
#define LHDR	18
#define LROW	17
#else
#define LHDR	16		/* a list: its header, a row */
#define LROW	14
#endif
#define is_list(w) (((struct folder *)(w)->data)->list)
#else
#define is_list(w) 0
#define LHDR	0
#define LROW	1
#endif

static int content_h(struct win *w)
{
	struct folder *f = w->data;
	int c = cols_of(w);

	if (is_list(w))
		return LHDR + f->n * LROW + 4;
	return ((f->n + c - 1) / c) * CELLH + 4;
}

static void clamp_scroll(struct win *w)
{
	struct folder *f = w->data;
	int m = content_h(w) - w->h;

	if (f->scroll > m)
		f->scroll = m;
	if (f->scroll < 0)
		f->scroll = 0;
}

static int item_icon(const struct item *it)
{
	int i;

	switch (it->kind) {
	case K_FOLDER: return I_FOLDER;
	case K_APP: return (i = app_icon(it->name)) >= 0 ? i : I_APP;
	case K_MACAPP: return (i = app_icon(it->name)) >= 0 ? i : I_APP;
	case K_TEXT: return I_TEXT;
	case K_SHORT: return it->sicon;
	default: return is_pkg(it->name) ? I_PKG : I_DOC;
	}
}

static void item_pos(struct win *w, int i, int *x, int *y)
{
	struct folder *f = w->data;
	int c = cols_of(w);

	if (is_list(w)) {
		*x = w->x;
		*y = w->y + LHDR + 2 + i * LROW - f->scroll;
		return;
	}
	*x = w->x + (i % c) * CELLW;
	*y = w->y + (i / c) * CELLH + 4 - f->scroll;
}

static void draw_scrollbar(struct win *w)
{
	struct folder *f = w->data;
	int x = w->x + w->w - SBW, y = w->y, ch = content_h(w), track = w->h - 2 * SBW, i;

#ifdef COLOR8
	vbar8(x, y, w->h, SBW, ch > w->h && track > SBW ?
	      y + SBW + (track - SBW) * f->scroll / (ch - w->h) : -1);
	return;
#endif

	/* (each part drawn once: white first, it flashed when drawn on the
	 * screen itself) */
	fill(x, y, x + 1, y + w->h, BLACK);
	fill(x + 1, y, x + SBW, y + SBW - 1, WHITE);
	fill(x + 1, y + w->h - SBW + 1, x + SBW, y + w->h, WHITE);
	fill(x, y + SBW - 1, x + SBW, y + SBW, BLACK);
	fill(x, y + w->h - SBW, x + SBW, y + w->h - SBW + 1, BLACK);
	for (i = 0; i < 5; i++) {		/* the arrows */
		fill(x + 8 - i, y + 4 + i, x + 9 + i, y + 5 + i, BLACK);
		fill(x + 8 - i, y + w->h - 5 - i, x + 9 + i, y + w->h - 4 - i, BLACK);
	}
	if (ch > w->h && track > SBW) {		/* scrollable: gray, the thumb */
		int ty = y + SBW + (track - SBW) * f->scroll / (ch - w->h);

		fill(x + 1, y + SBW, x + SBW, ty, GRAY);
		fill(x + 1, ty + 1, x + SBW - 1, ty + SBW - 1, WHITE);
		rect(x, ty, SBW, SBW, BLACK);
		fill(x + 1, ty + SBW, x + SBW, y + SBW + track, GRAY);
	} else
		fill(x + 1, y + SBW, x + SBW, y + w->h - SBW, WHITE);
}

#ifdef FINDER
/* a list's columns: the name's, the size's right edge, the kind's */
#define LNAME	22
static int lsize_x(struct win *w) { return w->w - SBW - 96; }
static int lkind_x(struct win *w) { return w->w - SBW - 88; }

/* small pictures for a list: a folder, a document, an application */
static const u16 mini[3][11] = {
	{ 0x7000, 0x8800, 0xfff0, 0x8010, 0x8010, 0x8010, 0x8010, 0x8010, 0xfff0, 0, 0 },
	{ 0x7f00, 0x4180, 0x41c0, 0x4040, 0x4040, 0x4040, 0x4040, 0x4040, 0x4040, 0x7fc0, 0 },
	{ 0x1e00, 0x2100, 0x4c80, 0x9e40, 0x9e40, 0x4c80, 0x2100, 0x1e00, 0, 0, 0 },
};

static void list_draw(struct win *w, struct rect r)
{
	struct folder *f = w->data;
	struct rect oc = clip;
	static const char *const hd[3] = { "Name", "Size", "Kind" };
	int i, hx[3] = { LNAME, lsize_x(w) - 30, lkind_x(w) };

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	for (i = 0; i < 3; i++) {	/* the header: the sorted column's underlined */
		text(w->x + hx[i], w->y + 2, hd[i], BLACK);
		if (i == f->sortby)
			fill(w->x + hx[i], w->y + 3 + font_h, w->x + hx[i] + str_w(hd[i]),
			     w->y + 4 + font_h, BLACK);
	}
	fill(w->x, w->y + LHDR - 1, w->x + w->w - SBW, w->y + LHDR, BLACK);
	clip = r_and(clip, R(w->x, w->y + LHDR, w->x + w->w - SBW, w->y + w->h));
	for (i = 0; i < f->n; i++) {
		struct item *it = &f->items[i];
		int x, y, sel = i == f->sel || it->picked || i == f->hl, n = strlen(it->name);
		char sz[12], nm[32];

		item_pos(w, i, &x, &y);
		if (y >= r.y1 || y + LROW <= r.y0)
			continue;
		blit(x + 4, y + 1, 12, 11, mini[it->kind == K_FOLDER ? 0 :
					     it->kind == K_APP || it->kind == K_MACAPP ? 2 : 1], P_SET);
		while (n > 1 && text_w(it->name, n) > lsize_x(w) - 40 - LNAME)
			n--;
		if (ren.on && ren.serial == f->serial && ren.item == i)
			ren_box(x + LNAME - 3, y - 1, 1);
		else {
		if (sel)
			fill(x + LNAME - 2, y, x + LNAME + text_w(it->name, n) + 2, y + LROW - 1, BLACK);
		memcpy(nm, it->name, n);
		nm[n] = 0;
		text(x + LNAME, y + (LROW - 1 - font_h) / 2, nm, sel ? WHITE : BLACK);
		}
		if (it->size >= 0) {		/* bytes, or K */
			strcpy(put_num(sz, it->size < 1024 ? it->size : (it->size + 1023) / 1024, 0),
			       it->size < 1024 ? " B" : "K");
			text(x + lsize_x(w) - str_w(sz), y + (LROW - 1 - font_h) / 2, sz, BLACK);
		} else
			text(x + lsize_x(w) - str_w("--"), y + (LROW - 1 - font_h) / 2, "--", BLACK);
		text(x + lkind_x(w), y + (LROW - 1 - font_h) / 2, kind_name(it), BLACK);
	}
	clip = oc;
	if (r.x1 > w->x + w->w - SBW)
		draw_scrollbar(w);
}
#endif

static void folder_draw(struct win *w, struct rect r)
{
	struct folder *f = w->data;
	int i;

#ifdef FINDER
	if (f->list) {
		list_draw(w, r);
		return;
	}
#endif
	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	for (i = 0; i < f->n; i++) {
		int x, y, sel = i == f->sel || f->items[i].picked || i == f->hl;

		item_pos(w, i, &x, &y);
		if (x >= r.x1 || x + CELLW <= r.x0 || y >= r.y1 || y + CELLH <= r.y0)
			continue;
		draw_icon(x + (CELLW - 32) / 2, y, item_icon(&f->items[i]), sel, 1);
#ifdef FINDER
		if (f->items[i].kind == K_SHORT)
			short_arrow(x + (CELLW - 32) / 2, y);
		if (ren.on && ren.serial == f->serial && ren.item == i) {
			ren_box(x + CELLW / 2, y + 34, 0);
			continue;
		}
#endif
		draw_label(x + CELLW / 2, y + 34, f->items[i].label, sel);
		if (f->items[i].label2[0])
			draw_label(x + CELLW / 2, y + 35 + font_h, f->items[i].label2, sel);
	}
	if (r.x1 > w->x + w->w - SBW)
		draw_scrollbar(w);
}

static void folder_cell_redraw(struct win *w, int i)
{
	int x, y;

	if (i < 0 || quiet())
		return;
	item_pos(w, i, &x, &y);
	if (is_list(w))
		repaint(r_and(R(x, max(y, w->y + LHDR), x + w->w - SBW, y + LROW), w_content(w)));
	else
		repaint(r_and(R(x, y, x + CELLW, y + CELLH), w_content(w)));
}

/* the selection: item i of w (or desktop icon d), nothing else */
static void select_only(struct win *keep, int idx, int d)
{
	int i, was;

	for (i = 0; i < nwins; i++) {
		struct folder *f = wins[i]->data;

		if (wins[i]->ops->draw == folder_draw) {
			int want = wins[i] == keep ? idx : -1;

			if (f->sel != want) {
				was = f->sel;
				f->sel = want;
				folder_cell_redraw(wins[i], was);
				folder_cell_redraw(wins[i], want);
			}
		}
	}
	if (dsel != d) {
		was = dsel;
		dsel = d;
		if (was >= 0)
			repaint(dicon_rect(was));
		if (d >= 0)
			repaint(dicon_rect(d));
	}
}

/* the console's Shift (1) and Command (Ctrl: 4): NugEdit's, or this */
#ifdef EDITOR
static int shift_state(void);
#else
static int shift_state(void)
{
	char c = 6;

	return ioctl(0, TIOCLINUX, &c) == 0 ? (u8)c : 0;
}
#endif

#ifdef EDITOR
static void nugedit_open(int drive, const char *path);
#endif
static void folder_open(int vol, const char *path, const char *name);
static void drag_start(struct win *w, int item, int desk);
static void mac_open_file(struct folder *f, struct item *it);
#ifdef FINDER
static int sel_count(struct folder *f);
static void drag_keep(void);
static void drag_box(struct folder *f);
static void picks_clear(void);
static void picks_clear_others(struct win *keep);
#endif

static const struct app *builtin(const char *name)
{
	int i;

	for (i = 0; i < NAPPS; i++)
		if (!strcasecmp(name, apps[i].name))
			return &apps[i];
	if (!strcasecmp(name, "nugmon"))
		return builtin("NugMon");
	if (!strcasecmp(name, "xeyes"))
		return builtin("Eyes");
	if (!strcasecmp(name, "nuginstall"))
		return builtin("NuggetInstall");
	return NULL;
}

/* is it us, by a link or under another name? (run, it'd take the screen) */
static int is_nugdesk(const char *path)
{
	struct stat a, b;

	return stat(path, &a) == 0 && stat("/bin/nugdesk", &b) == 0 && a.st_ino == b.st_ino &&
	       a.st_dev == b.st_dev;
}

static void open_fi(struct folder *f, struct item *it);

static void trash_dir(int vol, char *out);

static void open_item(struct win *w, int i)
{
	struct folder *f = w->data;

#ifdef FINDER
	if (f->items[i].kind == K_SHORT) {
		alert("This shortcut is in the Trash.\nDrag it to the desktop to use it again.",
		      "OK", NULL, NULL);
		return;
	}
	if (f->vol == TRASH) {		/* (where it is: its disk's Trash) */
		struct folder tf;

		memset(&tf, 0, sizeof(tf));
		tf.vol = f->items[i].vol;
		trash_dir(tf.vol, tf.path);
		open_fi(&tf, &f->items[i]);
		return;
	}
#endif
	open_fi(f, &f->items[i]);
}

#ifdef FINDER
/* a shortcut opened: what it's to (a folder, a file, an app) */
static void short_open(int i)
{
	struct dicon *d = &dicons[i];
	struct folder tf;
	struct item ti;
	char *e = strrchr(d->tpath, is_mac(d->tvol) ? ':' : '/');
	struct stat st;

	if (!is_mac(d->tvol) && stat(d->tpath, &st) < 0) {
		alert("What this shortcut opens isn't there any more.", "OK", NULL, NULL);
		return;
	}
	if (d->tkind == K_FOLDER) {
		/* (titled as the folder is, not the shortcut) */
		folder_open(d->tvol, d->tpath, e && e[1] ? e + 1 : d->name);
		return;
	}
	memset(&tf, 0, sizeof(tf));
	memset(&ti, 0, sizeof(ti));
	tf.vol = d->tvol;
	if (e) {
		int n = e - d->tpath;

		memcpy(tf.path, d->tpath, n < (int)sizeof(tf.path) ? n : (int)sizeof(tf.path) - 1);
		if (!n || (is_mac(d->tvol) && !strchr(tf.path, ':')))
			strcat(tf.path, is_mac(d->tvol) ? ":" : "/");
		strncpy(ti.name, e + 1, sizeof(ti.name) - 1);
	}
	ti.kind = d->tkind;
	open_fi(&tf, &ti);
}
#endif

static void open_fi(struct folder *f, struct item *it)
{
	const struct app *a;
	char full[170];

	child_of(f->vol, full, f->path, it->name);
	if (it->kind == K_FOLDER)
		folder_open(f->vol, full, it->name);
	else if (is_mac(f->vol))
		mac_open_file(f, it);
	else if (it->kind == K_APP) {
		if ((a = builtin(it->name)))
			a->run();
		else if (is_nugdesk(full)) {	/* (another of us: never) */
			char m[80];

			m[0] = 0;
			cat(m, sizeof(m), "\"", it->name, "\" isn't part of this desktop.", (char *)0);
			alert(m, "OK", NULL, NULL);
		} else if (is_app_file(full))	/* (one of the SDK's) */
#ifdef APPDISK
			app_launch_wait(full);
#else
			app_launch(full, NULL);
#endif
		else
			run_in_terminal("", full, it->name);
	}
#ifdef APPDISK
	else if (wp_open(full, it->name, 1))
		;
	else if (pic_open(full, it->name, 0))
		;
#endif
	else if (it->kind == K_FILE && is_pkg(it->name) && access("/apps/Packages", X_OK) == 0) {
		app_arg = full;		/* (Packages, asked to install it) */
		app_launch("/apps/Packages", NULL);
	}
	else if (it->kind == K_TEXT)
#ifdef EDITOR
		nugedit_open(-1, full);
#elif defined(PROFILE)
		edit_text(full, 1, it->name);
#else
		run_in_terminal("more ", full, it->name);
#endif
}

static int hit_item(struct win *w, int x, int y)
{
	struct folder *f = w->data;
	int c = cols_of(w), col = x / CELLW, row, i, ix, iy;

#ifdef FINDER
	if (is_list(w)) {		/* a row: its name's part */
		if (x >= w->w - SBW || y < LHDR)
			return -1;
		i = (y + f->scroll - LHDR - 2) / LROW;
		if (y + f->scroll - LHDR - 2 < 0 || i < 0 || i >= f->n || x >= lkind_x(w) + 70)
			return -1;
		return i;
	}
#endif
	if (x >= w->w - SBW || col >= c)
		return -1;
	row = (y + f->scroll - 4) / CELLH;
	i = row * c + col;
	if (i < 0 || i >= f->n || y + f->scroll - 4 < 0)
		return -1;
	item_pos(w, i, &ix, &iy);
	ix -= w->x;
	iy -= w->y;
	if ((y - iy < 33 && x - ix >= (CELLW - 32) / 2 && x - ix < (CELLW + 32) / 2) ||
	    (y - iy >= 33 && y - iy < 34 + (font_h + 1) * (f->items[i].label2[0] ? 2 : 1)))
		return i;
	return -1;
}

static void folder_click(struct win *w, int x, int y, int dbl)
{
	struct folder *f = w->data;
	int i;

	if (x >= w->w - SBW) {			/* the scroll bar */
		int page = w->h - CELLH, was = f->scroll;

		if (y < SBW)
			f->scroll -= CELLH;
		else if (y >= w->h - SBW)
			f->scroll += CELLH;
		else {
			int track = w->h - 2 * SBW, ch = content_h(w);
			int ty = ch > w->h ? SBW + (track - SBW) * f->scroll / (ch - w->h) : SBW;

			f->scroll += y < ty ? -page : page;
		}
		clamp_scroll(w);
		if (f->scroll != was)
			win_redraw(w);
		return;
	}
#ifdef FINDER
	if (f->list && y < LHDR) {		/* a column's heading: sorted by it */
		view_do(A_SORT, x >= lkind_x(w) ? 2 : x >= lsize_x(w) - 40 ? 1 : 0);
		return;
	}
#endif
	i = hit_item(w, x, y);
#ifdef FINDER
	if (i >= 0 && (shift_state() & 1)) {	/* Shift: one more selected, or one less */
		int was = f->sel;

		ren.pend = 0;
		if (dsel >= 0 || dpick)		/* (not the desktop's and a folder's at once) */
			select_only(w, f->sel, -1);
		picks_clear_others(w);
		if (f->sel >= 0)
			f->items[f->sel].picked = 1;
		f->items[i].picked = !f->items[i].picked;
		f->sel = f->items[i].picked ? i : -1;
		if (f->sel < 0)			/* (another of them the one, if any) */
			for (x = 0; x < f->n && f->sel < 0; x++)
				if (f->items[x].picked)
					f->sel = x;
		folder_cell_redraw(w, was);
		folder_cell_redraw(w, i);
		if (f->items[i].picked)
			drag_start(w, i, -1);
		return;
	}
	if (dbl && i >= 0 && (i == f->sel || f->items[i].picked)) {
		ren.pend = 0;
		picks_clear();
		select_only(w, i, -1);
		open_item(w, i);
		return;
	}
	if (i >= 0 && (f->items[i].picked || i == f->sel) && sel_count(f) > 1) {
		int was = f->sel;		/* (one of several: all dragged, or this one alone) */

		f->items[was >= 0 ? was : i].picked = 1;
		f->items[i].picked = 1;
		f->sel = i;
		folder_cell_redraw(w, was);
		drag_start(w, i, -1);
		drag_keep();
		return;
	}
#else
	if (dbl && i >= 0 && i == f->sel) {
		open_item(w, i);
		return;
	}
#endif
#ifdef FINDER
	/* a click on the name of what's selected: renamed, a moment later
	 * (if it's not a double click, or a drag) */
	if (!dbl && i >= 0 && i == f->sel) {
		int ix, iy;

		item_pos(w, i, &ix, &iy);
		if (f->list ? x >= LNAME - 2 : y - (iy - w->y) >= 33) {
			ren.pend = 1;
			ren.at = now_ms() + DBL_MS;
			ren.serial = f->serial;
			ren.item = i;
			ren.desk = -1;
		}
	}
#endif
#ifdef FINDER
	picks_clear();
#endif
	select_only(w, i, -1);
	if (i >= 0)
		drag_start(w, i, -1);
#ifdef FINDER
	else if (!f->list || y >= LHDR)	/* the space: a box, what it takes selected */
		drag_box(f);
#endif
}

static void folder_key(struct win *w, const char *s, int n)
{
	struct folder *f = w->data;

	if (n != 1)
		return;
	if (s[0] == 'W' - '@')			/* Command-W */
		win_close(w);
	else if (s[0] == 'O' - '@' && f->sel >= 0)	/* Command-O */
		open_item(w, f->sel);
}

static void folder_close(struct win *w)
{
	struct folder *f = w->data;

	free(f->items);
	free(f);
}

static void folder_resized(struct win *w)
{
	clamp_scroll(w);
}

static const struct win_ops folder_ops = { folder_draw, folder_key, folder_close, folder_click,
					   NULL, folder_resized };

#ifdef FINDER
/* the desktop has the focus: clicked since a window was (or none is open) */
static int desk_focus;
static struct win *desk_focus_w;

static int desk_focused(void)
{
	return !front() || (desk_focus && front() == desk_focus_w);
}

static void desk_arrange(void);

static struct folder *front_folder(void)
{
	struct win *w = front();

	return w && w->ops == &folder_ops ? w->data : NULL;
}

static void view_menu(void)
{
	struct folder *f = front_folder();
	static const char *const v[5] = { "as Icons", "as List", "by Name", "by Size", "by Kind" };
	int i;

	for (i = 0; i < 5; i++) {
		if (i == 2)
			add_mitem("", A_NONE, 0, 0);
		add_mitem(v[i], i < 2 ? A_VIEW : A_SORT, i < 2 ? i : i - 2, f != NULL);
		mitems[menu_n - 1].check = f && (i < 2 ? f->list == i : f->sortby == i - 2);
	}
	add_mitem("", A_NONE, 0, 0);
	add_mitem("Arrange", A_ARRANGE, 0, desk_focused());
}

/* the folder in front: icons or a list; sorted by name, size or kind */
static void view_do(int action, int arg)
{
	struct win *w = front();
	struct folder *f;

	if (!w || w->ops != &folder_ops)
		return;
	f = w->data;
	if (action == A_VIEW)
		f->list = arg;
	else {
		f->sortby = arg;
		sort_items(f);
	}
	f->sel = -1;
	f->scroll = 0;
	win_redraw(w);
}
#elif defined(APPMENUS)
/* (no Finder's focus here: the front window's menus, if one's open) */
static int desk_focused(void)
{
	return !front();
}
#endif

static int folder_serial;

/*
 * A folder's window sized to what's in it, as it opens: as many columns as
 * icons, 2 to 5, and as many rows as they take, 3 and a half at most (the
 * half row: there's more, scrolled to).
 */
static void folder_fit(struct win *w)
{
	struct folder *f = w->data;
	int n = f->n, c = n <= 2 ? 2 : n < 5 ? n : 5, rows = n ? (n + c - 1) / c : 1, h = rows * CELLH;

	if (h > 7 * CELLH / 2)
		h = 7 * CELLH / 2;
	w->w = c * CELLW + SBW;
	w->h = h + 4;
}

/* (a Mac disk's folder: its window shown once its listing's come, the
 * right size at once -- not shown empty, then sized again) */
#define NPEND	4
static struct win *pend_win[NPEND];

static void folder_show(struct win *w)
{
	struct folder *f = w->data;

	folder_fit(w);
	place(w);
	if (f->pw) {			/* (as it was before Free Memory) */
		w->x = min(max(f->px, 1), SW - 40);
		w->y = min(max(f->py, MBH + TOP), SH - 20);
		w->w = max(f->pw, w->minw);
		w->h = max(f->ph, w->minh);
	}
	win_add(w);
}

static void folder_open(int vol, const char *path, const char *name)
{
	struct win *w;
	struct folder *f;
	int i;

	for (i = 0; i < NPEND; i++)		/* (asked for already, its listing to come) */
		if (pend_win[i] && ((struct folder *)pend_win[i]->data)->vol == vol &&
		    !strcmp(((struct folder *)pend_win[i]->data)->path, path))
			return;
	for (i = 0; i < nwins; i++)		/* already open: to the front */
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->vol == vol &&
		    !strcmp(((struct folder *)wins[i]->data)->path, path)) {
			if (wins[i]->tile)
				restore_tile(wins[i]);
			else
				win_raise(wins[i]);
			return;
		}
	w = new_win(5 * CELLW + SBW, 3 * CELLH + 4, name, &folder_ops);
	f = calloc(1, sizeof(*f));
	if (!w || !f) {
		free(w);
		free(f);
		return;
	}
	strncpy(f->path, path, sizeof(f->path) - 1);
	f->vol = vol;
	f->sel = -1;
	f->hl = -1;
	f->serial = ++folder_serial;
	f->px = next_place[0];
	f->py = next_place[1];
	f->pw = next_place[2];
	f->ph = next_place[3];
	next_place[2] = 0;
	w->data = f;
	folder_load(f);
	w->flags = WF_GROW;
	w->icon = I_COUNT + WMI_FOLDER;
	/* (a disk's top folder: the disk's icon on its tile) */
	if ((!is_mac(vol) && dicons[vol].path && !strcmp(path, dicons[vol].path)) ||
	    (is_mac(vol) && strchr(path, ':') == path + strlen(path) - 1) || vol == TRASH)
		w->icon = dicons[vol].icon;
	w->minw = CELLW + SBW;
	w->minh = 3 * SBW + 8;
	if (f->loading)				/* (a Mac disk's: when its listing's come) */
		for (i = 0; i < NPEND; i++)
			if (!pend_win[i]) {
				pend_win[i] = w;
				return;
			}
	folder_show(w);
}

/* a folder window, by its serial number (it may have gone meanwhile) */
static struct win *folder_by_serial(int serial)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->serial == serial)
			return wins[i];
	for (i = 0; i < NPEND; i++)
		if (pend_win[i] && ((struct folder *)pend_win[i]->data)->serial == serial)
			return pend_win[i];
	return NULL;
}


/* ---- Mac floppies: hfsd (hfs/hfsd.c) does their work ---- */

/*
 * hfsd, an applet of the set's hfsutil, runs as long as we do (where it's
 * there: not on the single disk) and keeps each floppy's Mac volume
 * mounted. We ask it a line at a time and go on; its answers come back
 * through the main loop. The drives are looked at every 2 s (an ioctl on
 * each: is a disk in?); a disk put in is mounted, and shown on the desktop
 * under its name. NuggetInstall and Floppy Saver have the drives while
 * they're open (hold_drives).
 */
#ifdef MACDISK
#define MACFD_STATUS	_IOR(2, 0x60, int)	/* bit 0: a disk in, bit 1: locked */

struct hreq {
	char cmd[300];
	void (*k)(const char *ans, int ctx);	/* each line of the answer */
	int ctx;
};

static pid_t hd_pid;
static int hd_in = -1, hd_out = -1, hd_rn, hq_n, hq_sent, drives_held, have_drive[2];
static int drive_hd;		/* drive 1 is an HD20 on the external port (/dev/hd0) */
#ifdef PROFILE
static int hd_restarts, hd_again;	/* (the helper started again: hd_read) */
#endif

/* a drive's device: drive 1 the HD20's when that's there (hfsd's the same) */
static const char *drive_dev(int d)
{
	return d && drive_hd ? "/dev/hd0" : d ? "/dev/fd1" : "/dev/fd0";
}
static char hd_rbuf[320];
#define HQ_N	12
static struct hreq *hq;		/* [HQ_N] */
static long long floppy_at;

static void hd_send(void)
{
	if (hq_sent || !hq_n || hd_in < 0)
		return;
	tl("send", hq[0].cmd);
	write(hd_in, hq[0].cmd, strlen(hq[0].cmd));
	write(hd_in, "\n", 1);
	hq_sent = 1;
}

#ifdef UNIXHD
/*
 * (The SE/30's Nugget HD is Linux's /hd, not an HFS disk: a request for a
 * place there -- the wallpapers', the kept settings' -- done here, at once,
 * answered as hfsd answers: c a copy, g a part of a file into another, k a
 * folder made, x a file deleted, l a folder's listing; the rest, not done.)
 */
static void unix_ans(void (*k)(const char *, int), int ctx, char cmd, int good)
{
	char a[8] = { cmd, '\t', 0 };

	strcat(a, good ? "ok" : "err");
	if (k)
		k(a, ctx);
}

/* from's bytes off to off + len into a new file to (len -1: all of it) */
static int unix_copy(const char *from, long off, long len, const char *to)
{
	char buf[4096];
	int i = open(from, O_RDONLY), o, good = 1;

	if (i < 0)
		return 0;
	if (off && lseek(i, off, SEEK_SET) != off) {
		close(i);
		return 0;
	}
	if ((o = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
		close(i);
		return 0;
	}
	while (len) {
		long n = read(i, buf, len < 0 || len > (long)sizeof(buf) ? (long)sizeof(buf) : len);

		if (n < 0 || (n > 0 && write(o, buf, n) != n))
			good = 0;
		if (n <= 0)
			break;
		if (len > 0)
			len -= n;
	}
	close(i);
	close(o);
	return good;
}

static void unix_ask(void (*k)(const char *, int), int ctx, char cmd, const char *b, const char *c)
{
	switch (cmd) {
	case 'c':
		unix_ans(k, ctx, cmd, unix_copy(b, 0, -1, c));
		return;
	case 'g': {		/* (c: off, len, the file to: tabs between) */
		char t[300], *l, *f;
		long off;

		t[0] = 0;
		cat(t, sizeof(t), c ? c : "", (char *)0);
		if (!(l = strchr(t, '\t')) || !(f = strchr(l + 1, '\t'))) {
			unix_ans(k, ctx, cmd, 0);
			return;
		}
		*l++ = 0, *f++ = 0;
		off = atoi_(t);
		unix_ans(k, ctx, cmd, unix_copy(b, off, atoi_(l), f));
		return;
	}
	case 'k':
		unix_ans(k, ctx, cmd, mkdir(b, 0755) == 0 || errno == EEXIST);
		return;
	case 'p': {		/* (where its bytes are: the file itself its "device",
				 * one run from its start -- read there as hfsd's) */
		struct stat st;
		char line[340], nb[16];

		if (stat(b, &st) < 0 || !S_ISREG(st.st_mode)) {
			unix_ans(k, ctx, cmd, 0);
			return;
		}
		put_num(nb, ((long)st.st_size + 511) / 512, 0)[0] = 0;
		line[0] = 0;
		cat(line, sizeof(line), "e\t0\t", nb, (char *)0);
		if (k)
			k(line, ctx);
		put_num(nb, (long)st.st_size, 0)[0] = 0;
		line[0] = 0;
		cat(line, sizeof(line), "p\tok\t", b, "\t", nb, (char *)0);
		if (k)
			k(line, ctx);
		return;
	}
	case 'x':
		unix_ans(k, ctx, cmd, unlink(b) == 0 || rmdir(b) == 0 || errno == ENOENT);
		return;
	case 'l': {		/* (each: e, kind, type, creator, size, name -- a
				 * file a MacPaint document's, PNTG, if it starts as
				 * one: a version long of 0 to 3) */
		DIR *dir = opendir(b);
		struct dirent *e;

		if (!dir) {
			unix_ans(k, ctx, cmd, 0);
			return;
		}
		while ((e = readdir(dir))) {
			char path[300], line[300], sz[16];
			struct stat st;
			unsigned char v[4];
			int fd, pntg = 0;

			if (e->d_name[0] == '.')
				continue;
			path[0] = 0;
			cat(path, sizeof(path), b, "/", e->d_name, (char *)0);
			if (stat(path, &st) < 0)
				continue;
			if (S_ISREG(st.st_mode) && st.st_size > 512 && (fd = open(path, O_RDONLY)) >= 0) {
				pntg = read(fd, v, 4) == 4 && !v[0] && !v[1] && !v[2] && v[3] <= 3;
				close(fd);
			}
			put_num(sz, S_ISDIR(st.st_mode) ? 0 : (long)st.st_size, 0)[0] = 0;
			line[0] = 0;
			cat(line, sizeof(line), "e\t", S_ISDIR(st.st_mode) ? "d" : "f", "\t",
			    pntg ? "PNTG" : "", "\t", pntg ? "MPNT" : "", "\t", sz, "\t", e->d_name,
			    (char *)0);
			if (k)
				k(line, ctx);
		}
		closedir(dir);
		unix_ans(k, ctx, cmd, 1);
		return;
	}
	}
	unix_ans(k, ctx, cmd, 0);
}
#endif

#ifdef UNIXHD
static void app_disk_k(const char *a, int ci);
static void hfs_ask(void (*k)(const char *, int), int ctx, const char *a, const char *b,
		    const char *c);

/* an app's request with "@0:" (the startup disk's) in it: done on /hd (1),
 * or not one (0). Its first two places translated; the rest (g's offset,
 * length, file) as they are, after the second. */
static int unix_app_ask(char *req, int ci)
{
	char f[3][200], *t, *p;
	int n = 0, hd = 0, i;

	if (!strcmp(req, "n\t@0")) {	/* (the startup disk's name) */
		app_disk_k("n\tok\tNugget HD", ci);
		return 1;
	}
	for (p = req; n < 3; n++) {
		t = n < 2 ? strchr(p, '\t') : NULL;
		if (t)
			*t = 0;
		if (n && !strncmp(p, "@0:", 3)) {
			f[n][0] = 0;
			cat(f[n], sizeof(f[n]), "/hd/", p + 3, (char *)0);
			for (i = 4; f[n][i]; i++)
				if (f[n][i] == ':')
					f[n][i] = '/';
			hd = 1;
		} else {
			f[n][0] = 0;
			cat(f[n], sizeof(f[n]), p, (char *)0);
		}
		if (t)
			*t = '\t';
		if (!t) {
			n++;
			break;
		}
		p = t + 1;
	}
	if (!hd)
		return 0;
	hfs_ask(app_disk_k, ci, f[0], n > 1 ? f[1] : NULL, n > 2 ? f[2] : NULL);
	return 1;
}
#endif

/* a request: fields joined by tabs (k: told each line of the answer) */
static void hfs_ask(void (*k)(const char *, int), int ctx, const char *a, const char *b,
		    const char *c)
{
	struct hreq *r;

#ifdef UNIXHD
	if ((b && !strncmp(b, "/hd/", 4)) ||	/* (Nugget HD's: done here) */
	    (a[0] == 'c' && c && !strncmp(c, "/hd/", 4))) {
		unix_ask(k, ctx, a[0], b, c);
		return;
	}
#endif

	if (!hq)
		hq = calloc(HQ_N, sizeof(*hq));
	if (hd_in < 0 || !hq || hq_n == HQ_N) {
		if (k)
			k("? err no Mac disk helper", ctx);
		return;
	}
	r = &hq[hq_n++];
	r->cmd[0] = 0;
	cat(r->cmd, sizeof(r->cmd), a, b ? "\t" : "", b ? b : "", c ? "\t" : "", c ? c : "",
	    (char *)0);
#ifdef APPDISK
	pfc_touched(r->cmd);
#endif
	r->k = k;
	r->ctx = ctx;
	hd_send();
}

/* (as hfs_ask, but next -- ahead of those waiting, after the one being
 * done: a read that's waited for, the desktop's picture at the start, not
 * behind the listings asked for as the disk came) */
static void hfs_ask_next(void (*k)(const char *, int), int ctx, const char *a, const char *b,
			 const char *c)
{
	int n = hq_n, was = hq_sent, at = was ? 1 : 0;

	hq_sent = 1;			/* (none sent by asking: the first waiting
					 * would go ahead of it) */
	hfs_ask(k, ctx, a, b, c);
	hq_sent = was;
	if (hq_n == n + 1 && n > at) {
		struct hreq r = hq[n];

		memmove(hq + at + 1, hq + at, (n - at) * sizeof(hq[0]));
		hq[at] = r;
	}
	hd_send();
}

#ifdef PROFILE
static void hfsd_start(void);
static void mount(int d);
#endif

static void hd_read(void)
{
	char b[128];
	int n = read(hd_out, b, sizeof(b)), i;

	if (n <= 0) {			/* gone: no more Mac disks */
		void (*wk[HQ_N])(const char *, int);
		int wc[HQ_N], nw = hq_n, j;

		fd_unwatch(hd_out);
		close(hd_out);
		hd_out = -1;
		close(hd_in);
		hd_in = -1;
		/*
		 * (killed: by the kernel, short of memory -- the Lisa, an app
		 * too big for it copied to the RAM disk. What it was asked is
		 * answered no, so nothing waits on it for good -- the Wait
		 * box up forever, the disk's windows dead -- and on the
		 * ProFile it starts again, the ProFile mounted again by it)
		 */
		for (j = 0; j < nw; j++) {
			wk[j] = hq[j].k;
			wc[j] = hq[j].ctx;
		}
		hq_n = 0;
		hq_sent = 0;
		hd_rn = 0;
		hd_pid = 0;		/* (the main loop's waitpid has it) */
#ifdef PROFILE
		if (hd_restarts < 8) {
			hd_restarts++;
			hd_again = 1;
			hfsd_start();
			hd_again = 0;
			if (hd_in >= 0)
				mount(0);
		}
#endif
		for (j = 0; j < nw; j++)
			if (wk[j])
				wk[j]("?\terr\tnot enough memory", wc[j]);
		return;
	}
	for (i = 0; i < n; i++) {
		struct hreq r;

		if (b[i] != '\n') {
			if (hd_rn < (int)sizeof(hd_rbuf) - 1)
				hd_rbuf[hd_rn++] = b[i];
			continue;
		}
		hd_rbuf[hd_rn] = 0;
		hd_rn = 0;
		if (!hq_n)
			continue;
		if (hd_rbuf[0] == 'e') {		/* a line of a listing */
			if (hq[0].k)
				hq[0].k(hd_rbuf, hq[0].ctx);
			continue;
		}
		tl("done", hd_rbuf);
#ifdef PROFILE
		hd_restarts = 0;		/* (it's answering: well again) */
#endif
		r = hq[0];			/* done: the next one goes */
		memmove(hq, hq + 1, (--hq_n) * sizeof(hq[0]));
		hq_sent = 0;
		if (r.k)
			r.k(hd_rbuf, r.ctx);
		hd_send();
	}
}

/* field n of a tab-split answer, into out */
static const char *field(const char *a, int n, char *out, int len)
{
	int k = 0;

	while (n-- > 0 && (a = strchr(a, '\t')))
		a++;
	if (!a)
		a = "";
	while (*a && *a != '\t' && k < len - 1)
		out[k++] = *a++;
	out[k] = 0;
	return out;
}

static int ok(const char *a)
{
	return !strncmp(a + 1, "\tok", 3);
}

static int mac_ready(void)
{
	return hd_in >= 0 && !drives_held;
}

#ifdef APPDISK
static void run_clean(void);
#endif

#ifndef PROFILE
/* the hard disk's volume name, read straight off it (its HFS partition's,
 * through the partition map; or the whole disk's): 0 if it hasn't one */
static int hd_vname(char *name)
{
	unsigned char b[512];
	long start = 0, i, n = 1;
	int fd = open("/dev/hd0", O_RDONLY), ok = 0;

	if (fd < 0)
		return 0;
	if (pread(fd, b, 512, 0) == 512 && b[0] == 'E' && b[1] == 'R')
		for (i = 1; i <= n && i < 64; i++) {	/* (the map's entries: blocks 1 on) */
			if (pread(fd, b, 512, i * 512) != 512 || b[0] != 'P' || b[1] != 'M')
				break;
			n = (long)b[4] << 24 | (long)b[5] << 16 | b[6] << 8 | b[7];
			if (!memcmp(b + 48, "Apple_HFS", 10)) {
				start = (long)b[8] << 24 | (long)b[9] << 16 | b[10] << 8 | b[11];
				break;
			}
		}
	if (pread(fd, b, 512, (start + 2) * 512) == 512 && b[0] == 'B' && b[1] == 'D' &&
	    b[0x24] > 0 && b[0x24] <= 27) {
		memcpy(name, b + 0x25, b[0x24]);
		name[b[0x24]] = 0;
		ok = 1;
	}
	close(fd);
	return ok;
}
#endif

static void mount(int d);

static void hfsd_start(void)
{
	int pin[2], pout[2];

#ifdef PROFILE
	static const char helper[] = "/bin/pfs";
#else
	static const char helper[] = "/bin/hfsd";
#endif

	if (access(helper, X_OK) || pipe(pin) < 0)
		return;
	if (pipe(pout) < 0) {
		close(pin[0]);
		close(pin[1]);
		return;
	}
	hd_pid = vfork();
	if (hd_pid == 0) {
		dup2(pin[0], 0);
		dup2(pout[1], 1);
		close(pin[0]);
		close(pin[1]);
		close(pout[0]);
		close(pout[1]);
#ifdef PROFILE
		execl(helper, "pfs", "-s", (char *)0);
#else
		execl(helper, "hfsd", (char *)0);
#endif
		_exit(127);
	}
	close(pin[0]);
	close(pout[1]);
	if (hd_pid < 0) {
		close(pin[1]);
		close(pout[0]);
		return;
	}
	hd_in = pin[1];
	hd_out = pout[0];
	fcntl(hd_in, F_SETFD, FD_CLOEXEC);
	fcntl(hd_out, F_SETFD, FD_CLOEXEC);
	fd_watch(hd_out, hd_read);
#ifdef PROFILE
	if (hd_again)		/* (again, killed: the apps' copies kept) */
		return;
	run_clean();
	#ifdef AMIGA
	have_drive[0] = 1;
#else
	have_drive[0] = !access("/dev/profile", F_OK);
#endif
#else
	have_drive[0] = !access("/dev/fd0", F_OK);
	have_drive[1] = !access("/dev/fd1", F_OK);
	/* a hard disk (HD20, SCSI): drive 1, before an external floppy --
	 * shown grayed under its name at once, till hfsd has it mounted */
	if (!access("/dev/hd0", F_OK)) {
		have_drive[1] = drive_hd = 1;
		if (hd_vname(dicons[3].name)) {
			dicons[3].icon = I_HD;
			dicons[3].dim = 1;
		}
		mount(1);		/* (now: not at the drives' first look, 2 s on) */
	}
#endif
}

/* the floppies' changes out, hfsd gone (it unmounts them as it goes):
 * before a restart or shutdown, and when we quit */
static void hfsd_stop(void)
{
	if (hd_in < 0)
		return;
	close(hd_in);
	hd_in = -1;
	if (hd_pid > 0)
		waitpid(hd_pid, NULL, 0);
	hd_pid = 0;
}

static void icon_changed(int i)
{
	if (dsel == i && !shown(i))
		dsel = -1;
	repaint(dicon_rect(i));
}

static void close_vol_wins(int vol)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->vol == vol)
			win_close(wins[i]);
}

#if defined(EDITOR) || defined(PROFILE) || defined(APPDISK)
static void prefs_look(int d);
#endif
#ifdef EDITOR
static void nw_load(int d, int win);
static int net_up(void);
#endif

static void mounted(const char *a, int d)
{
	struct dicon *v = &dicons[2 + d];
	char t[32];

	if (ok(a)) {
		v->state = VS_HFS;
		field(a, 2, v->name, sizeof(v->name));
		v->locked = field(a, 3, t, sizeof(t))[0] == '1';
#if defined(AMIGA)
		v->icon = I_FLOPPY;
#elif defined(PROFILE)
		v->icon = I_HD;
#else
		v->icon = d && drive_hd ? I_HD : I_FLOPPY;
#endif
#if defined(EDITOR) || defined(PROFILE) || defined(APPDISK)
		prefs_look(d);		/* (its desktop pattern, if it keeps one) */
#ifdef FINDER
		trash_look();		/* (its Trash: full or not) */
#endif
#endif
#ifdef APPDISK
		pf_apps_scan(d);	/* (its Applications: the Apps menu's -- grayed
					 * till they're in it: pf_listed) */
		v->dim = 1;
#endif
#ifdef EDITOR
		if (!net_up())		/* (its network settings: connected so) */
			nw_load(d, 0);
#endif
	} else if (!strncmp(a, "m\tnug", 5)) {
#ifdef AMIGA
		v->state = VS_EMPTY;	/* (the one we started from: nothing on it to see) */
		v->dim = 0;
		return;
#endif
		v->state = VS_NUGGET;
		strcpy(v->name, SYSNM " disk");
		v->icon = I_FLOPPY;
	} else {
		v->state = VS_OTHER;
		strcpy(v->name, "Unreadable");
		v->icon = I_BADDISK;
	}
#ifdef APPDISK
	if (!ok(a))
#endif
		v->dim = 0;
	icon_changed(2 + d);
}

static void mount(int d)
{
	char n[2] = { '0' + d, 0 };

	dicons[2 + d].state = VS_LOOK;
	hfs_ask(mounted, d, "m", n, NULL);
}

static struct appc *full_c;

/* every 2 s, while hfsd isn't busy: disks put in (not while a game has the
 * whole screen: a look at a drive is the processor's for a moment, a
 * game's frame late -- a hitch every 2 s; after, the next look sees it) */
#ifdef AMIGA
static void ejected(const char *a, int d);

/* what the drives have in them, and how often that's changed (the
 * kernel's count): 0 no disk in either */
static unsigned drives_look(void)
{
	unsigned sig = 0;
	int d, fd, st;

	fd = open("/dev/hd0", O_RDONLY);	/* (a hard disk: always there, seen when
						 * there's no floppy of ours: pfs) */
	if (fd >= 0) {
		sig = 1;
		close(fd);
	}

	for (d = 0; d < 2; d++) {
		st = 0;
		fd = open(drive_dev(d), O_RDONLY | O_NONBLOCK);
		if (fd >= 0) {
			ioctl(fd, MACFD_STATUS, &st);
			close(fd);
		}
		if (st & 1)
			sig = sig * 31 + (unsigned)st * 2 + d;
	}
	return sig;
}
#endif

static void floppy_tick(void)
{
	int d, fd, st;

	if (hd_in < 0 || drives_held || hq_n || loop_ms - floppy_at < 2000 || full_c)
		return;
	floppy_at = loop_ms;
#ifdef AMIGA
	{
		/* (a disk changed, by hand: an Amiga's drive doesn't say
		 * before it goes) */
		static unsigned was;
		unsigned now = drives_look();

		if (now == was)
			return;
		was = now;
		if (dicons[2].state != VS_EMPTY) {
			close_vol_wins(2);
			ejected(NULL, 0);
		}
		if (now)
			mount(0);
		return;
	}
#endif
#ifdef PROFILE
	if (have_drive[0] && dicons[2].state == VS_EMPTY)	/* (once, at the start) */
		mount(0);
	return;
#endif
	for (d = 0; d < 2; d++) {
		if (!have_drive[d] || dicons[2 + d].state != VS_EMPTY)
			continue;
		st = 0;
		fd = open(drive_dev(d), O_RDONLY | O_NONBLOCK);
		if (fd >= 0) {
			ioctl(fd, MACFD_STATUS, &st);
			close(fd);
		}
		if (st & 1)
			mount(d);
	}
}

static void ejected(const char *a, int d)
{
	dicons[2 + d].state = VS_EMPTY;
#ifdef APPDISK
	pf_gone(2 + d);
#endif
	icon_changed(2 + d);
}

static void eject(int i)
{
	char n[2] = { '0' + i - 2, 0 };

#ifdef PROFILE
	return;				/* (the ProFile: never) */
#endif
	if (!is_mac(i) || !shown(i) || (i == 3 && drive_hd))
		return;			/* (nor the HD20) */
	close_vol_wins(i);
	dicons[i].state = VS_LOOK;	/* (not looked at again till it's out) */
	icon_changed(i);
	hfs_ask(ejected, i - 2, "j", n, NULL);
}

/* NuggetInstall's, Floppy Saver's: the drives let go of, then back */
static void hold_drives(void)
{
	int d;

	if (drives_held++ || hd_in < 0)
		return;
	for (d = 0; d < 2; d++)
		if (dicons[2 + d].state != VS_EMPTY) {
			char n[2] = { '0' + d, 0 };

			close_vol_wins(2 + d);
			dicons[2 + d].state = VS_EMPTY;
#ifdef APPDISK
			pf_gone(2 + d);
#endif
			icon_changed(2 + d);
			hfs_ask(NULL, 0, "u", n, NULL);
		}
}

static void release_drives(void)
{
	if (drives_held)
		drives_held--;
	floppy_at = 0;
}

#endif

/* ---- the Wait box, as a window of its own (nothing else can be done) ---- */

static void waitw_draw(struct win *w, struct rect r)
{
	int y, tw = 60, th = 50, tx = w->x + 16, ty = w->y + (WAIT_H - th) / 2;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	rect(w->x, w->y, w->w, WAIT_H, BLACK);
	rect(w->x + 3, w->y + 3, w->w - 6, WAIT_H - 6, BLACK);
	rect(w->x + 4, w->y + 4, w->w - 8, WAIT_H - 8, BLACK);
	for (y = 0; y < th; y++) {
		int half = (tw / 2) * (th - 1 - y) / (th - 1);

		fill(tx + tw / 2 - half, ty + y, min(tx + tw / 2 + half + 1, tx + tw), ty + y + 1, BLACK);
	}
	text(tx + (tw - str_w("Wait")) / 2, ty + 3, "Wait", WHITE);
	text(tx + tw + 20, w->y + (WAIT_H - font_h) / 2, w->title, BLACK);
}

static const struct win_ops waitw_ops = { waitw_draw };

static struct win *wait_open(const char *msg)
{
	/* (as wide as its message needs: "Opening Great Borrow Car 6..."
	 * ran past the edge) */
	struct win *w = new_win(max(WAIT_W, 16 + 60 + 20 + str_w(msg) + 20), WAIT_H, msg, &waitw_ops);

	if (!w)
		return NULL;
	w->flags = WF_PLAIN | WF_MODAL | WF_NOMOVE;
	w->x = (SW - w->w) / 2;
	w->y = (SH - WAIT_H) / 2;
	win_add(w);
	return w;
}

#ifdef MACDISK
static struct win *init_wait;

static void init_done(const char *a, int d)
{
	char w[100], m[160];

	if (init_wait)
		win_close(init_wait);
	init_wait = NULL;
	if (!ok(a)) {
		m[0] = 0;
		cat(m, sizeof(m), "Initializing failed (", field(a, 2, w, sizeof(w)),
		    ").\nIf the disk is locked, unlock it and try again.", (char *)0);
		alert(m, "OK", NULL, NULL);
	}
	mount(d);
}

static int init_drive;

static void init_ok(int yes)
{
	char n[2] = { '0' + init_drive, 0 };

	if (!yes)
		return;
	close_vol_wins(2 + init_drive);
	dicons[2 + init_drive].state = VS_LOOK;
	init_wait = wait_open("Initializing...");
#ifdef PROFILE
	hfs_ask(init_done, init_drive, "v", n, DISKNM);
#else
	hfs_ask(init_done, init_drive, "v", n, "Untitled");
#endif
}

static void initialize(int i)
{
	struct dicon *v = &dicons[i];
	char m[200];

	if (!is_mac(i) || !shown(i))
		return;
	init_drive = i - 2;
	m[0] = 0;
#ifdef PROFILE
	if (v->state == VS_HFS)
		cat(m, sizeof(m), "Erase everything on \"", v->name, "\"?\nThe files and folders on it "
		    "will be lost.", (char *)0);
	else
		cat(m, sizeof(m), "The " DISKNM "'s files couldn't be read.\nInitialize them? "
		    "Everything there will be erased.", (char *)0);
	alert(m, "Cancel", v->state == VS_HFS ? "Erase" : "Initialize", init_ok);
	return;
#endif
	if (v->state == VS_HFS)
		cat(m, sizeof(m), "Erase the disk \"", v->name, "\"?\nEverything on it will be lost.",
		    (char *)0);
	else if (v->state == VS_NUGGET)
		cat(m, sizeof(m), "This is a Nugget Linux disk, not a Mac disk.\nInitialize it as a "
		    "Mac disk? Nugget Linux\non it will be erased.", (char *)0);
	else
		cat(m, sizeof(m), "This disk couldn't be read as a Mac disk.\nInitialize it? "
		    "Everything on it will be erased.", (char *)0);
	alert(m, "Cancel", v->state == VS_HFS ? "Erase" : "Initialize", init_ok);
}

/* a Mac folder's listing: an item a line ("e K TYPE CREATOR SIZE NAME") */
static int listed_vol = 2;		/* (a Trash listing's disk: trash_listed0, 1) */
static void listed(const char *a, int serial)
{
	struct win *w = folder_by_serial(serial);
	struct folder *f;
	char k[4], name[40];

	if (!w)
		return;
	f = w->data;
	if (a[0] == 'e') {
		struct item *it;
		char sz[12];

		field(a, 1, k, sizeof(k));
		field(a, 5, name, sizeof(name));
#ifdef FINDER
		if (name[0] == '.')		/* (the Trash's own folder, and such) */
			return;
#endif
		it = add_item(f, name, k[0] == 'd' ? K_FOLDER : k[0] == 't' ? K_TEXT :
			      nug_app_line(a, k) ? K_MACAPP : K_FILE);
		if (it && f->vol == TRASH)
			it->vol = listed_vol;	/* (that disk's Trash) */
#ifdef WALLPICS
		{
			char ty[6];	/* (a MacPaint document: Scribble's to open) */

			if (it && it->kind == K_FILE && !strcmp(field(a, 2, ty, sizeof(ty)), wpt(T_PNTG)))
				it->sicon = 1;
		}
#endif
		field(a, 4, sz, sizeof(sz));
		if (it && k[0] != 'd' && sz[0] >= '0' && sz[0] <= '9') {
			int q;

			it->size = 0;
			for (q = 0; sz[q] >= '0' && sz[q] <= '9'; q++)
				it->size = it->size * 10 + sz[q] - '0';
		}
		return;
	}
	f->loading = 0;
	sort_items(f);
	{
		int i;

		for (i = 0; i < NPEND; i++)	/* (its window waited for this: shown now) */
			if (pend_win[i] == w) {
				pend_win[i] = NULL;
				folder_show(w);
				return;
			}
	}
	clamp_scroll(w);
	win_redraw(w);
}

static void mac_list(struct folder *f)
{
	char loc[130] = "@0";

	loc[1] = '0' + f->vol - 2;
	strncat(loc, f->path, sizeof(loc) - 3);
	f->loading = 1;
	hfs_ask(listed, f->serial, "l", loc, NULL);
}

/* a Mac disk's file opened: text, a copy in /tmp to read */
static char view_title[32];

static void viewed(const char *a, int ctx)
{
	char w[100], m[160];

	if (ok(a)) {
		run_in_terminal("more ", "/tmp/.view", view_title);
		return;
	}
	m[0] = 0;
	cat(m, sizeof(m), "The file couldn't be read (", field(a, 2, w, sizeof(w)), ").", (char *)0);
	alert(m, "OK", NULL, NULL);
}

#ifdef APPDISK
/*
 * A program on the ProFile: copied to the RAM disk (/tmp/.runN-name), run
 * there in a terminal, deleted when the terminal closes. pfs makes the copy at its full size first,
 * so ramfs keeps it in one piece and the program's code runs from it, as
 * from the root: no second copy loaded.
 */
static char run_path[64], run_title[32];
static char run_arg[170];		/* (for an app: a document for it to open) */
static char run_loc[80];		/* (where on the ProFile it's from) */
static int run_n, run_slot = -1, run_retry;
static struct win *run_wait;
/* the Wait box kept up from the copy till the app's first window opens
 * (an app makes its pictures and the rest first: gone, it seemed to have
 * crashed) */
static struct win *pending_wait, *launch_wait;
static struct appc *launch_app;
static long long launch_t;

static void launch_wait_done(void)
{
	if (launch_wait)
		win_close(launch_wait);
	launch_wait = NULL;
	launch_app = NULL;
}

/*
 * The apps' copies, kept: an app's copy (/tmp/.runcK-Name) stays on the
 * RAM disk after it quits, so opening it again skips the copy -- most of
 * the wait -- and a second of it runs from the same copy, so its code is
 * shared (it needs only its data). Kept while nothing needs the room: an
 * app that can't start, or a copy that can't be made, has the unused ones
 * deleted and is tried again; and at most PFC_KEEP of them unused. A
 * change to the ProFile there (a copy onto it, a delete, a rename, a
 * disk going) forgets them.
 */
#define NPFC		6
#define PFC_KEEP	(96 * 1024)
static struct pfc {
	char loc[80];			/* ProFile:folder:name; "" a free slot */
	char path[48];
	long size;
	unsigned used;			/* (when last opened: the oldest goes first) */
} pfc[NPFC];
static unsigned pfc_clock;
static int pfc_busy(const char *path);	/* (an app runs from it) */
static void pfc_orphan(const char *path);	/* (deleted when it ends) */

static void pfc_drop(struct pfc *e)
{
	if (!e->loc[0])
		return;
	if (pfc_busy(e->path))
		pfc_orphan(e->path);
	else
		unlink(e->path);
	e->loc[0] = 0;
}

/* all of them deleted, those apps run from too (they're loaded: the
 * file's only for the next start) -- an app asked for room */
static void pfc_room(void)
{
	int i;

	for (i = 0; i < NPFC; i++)
		if (pfc[i].loc[0]) {
			unlink(pfc[i].path);
			pfc[i].loc[0] = 0;
		}
}

/* the copies no app runs from, deleted (but keep's): how many */
static int pfc_free_unused(const char *keep)
{
	int i, n = 0;

	for (i = 0; i < NPFC; i++)
		if (pfc[i].loc[0] && !pfc_busy(pfc[i].path) && (!keep || strcmp(keep, pfc[i].path))) {
			pfc_drop(&pfc[i]);
			n++;
		}
	return n;
}

/* MemAvailable (free, and the page cache that can go), in bytes (-1: unknown) */
static long mem_free(void)
{
	char b[200], *q;
	int fd = open("/proc/meminfo", O_RDONLY), n;

	if (fd < 0)
		return -1;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	if (n <= 0)
		return -1;
	b[n] = 0;
	if (!(q = strstr(b, "MemAvailable:")))
		return -1;
	return atoi_(q + 13) * 1024;
}

/* the unused ones kept to PFC_KEEP, and while MemAvailable stays over
 * PFC_FREE, the oldest deleted first */
#define PFC_FREE	(32 * 1024)
/* (an app started with less available than this uses its copy up: ran_go) */
#define PFC_ROOMY	(160 * 1024)
static void pfc_trim(void)
{
	long fr = mem_free();

	for (;;) {
		long t = 0;
		int i, old = -1;

		for (i = 0; i < NPFC; i++)
			if (pfc[i].loc[0] && !pfc_busy(pfc[i].path)) {
				t += pfc[i].size;
				if (old < 0 || pfc[i].used < pfc[old].used)
					old = i;
			}
		if (old < 0 || (t <= PFC_KEEP && (fr < 0 || fr >= PFC_FREE)))
			return;
		if (fr >= 0)
			fr += pfc[old].size;
		pfc_drop(&pfc[old]);
	}
}

/* a request for the disk helper: if it changes the ProFile where a copy
 * came from (or the disk goes), that copy's forgotten */
static void pfc_touched(const char *cmd)
{
	char f[3][90];
	int i, k, n;

	if (cmd[0] == 'u' || cmd[0] == 'j') {
		for (i = 0; i < NPFC; i++)
			pfc_drop(&pfc[i]);
		return;
	}
	if (!strchr("cxrkf", cmd[0]))
		return;
	for (k = 0; k < 3; k++)
		field(cmd, k, f[k], sizeof(f[k]));
	for (k = cmd[0] == 'c' ? 2 : 1; k < 3; k++) {	/* (a copy: only its target) */
		if (f[k][0] != '@' || !f[k][1])
			continue;
		n = strlen(f[k]);	/* (with its drive: pfc's locs have theirs) */
		for (i = 0; i < NPFC; i++)
			if (pfc[i].loc[0] && !strncasecmp(pfc[i].loc, f[k], n) &&
			    (!pfc[i].loc[n] || pfc[i].loc[n] == ':'))
				pfc_drop(&pfc[i]);
	}
}

#ifdef ROOMCHECK
/*
 * Room for an app, looked for before it starts. The Plus has no MMU: a
 * program's memory can't be moved, and each of its pieces needs a free
 * one as big, a power of two (its copy on the RAM disk, then its data,
 * bss and stack; its code runs from the copy). Short, the kept copies are
 * deleted; still short, Free Memory is offered: the desktop quits and
 * starts again, giving back all its own pieces, scattered across memory
 * -- the app started first, then its folder windows opened where they
 * were.
 */
static int apps_open(void);
static void room_ok(int yes);
static void again_ready(int vol);
static int again_run;			/* (the app being started after Free Memory: not offered again) */
static char room_loc[170], room_name[32], room_arg[160];

static unsigned long pow2_up(unsigned long n)
{
	unsigned long b = 4096;

	if (free_runs < 0)
		free_run();
	if (free_runs)		/* (any run of pages will do: whole pages) */
		return (n + 4095) & ~4095UL;

	while (b < n)
		b <<= 1;
	return b;
}

/* the piece its data, bss and stack take (binfmt_flat's), 0 unknown */
static unsigned long app_data_need(const char *path)
{
	unsigned char h[40];
	unsigned long v[9], extra;
	int fd = open(path, O_RDONLY), n, i;

	if (fd < 0)
		return 0;
	n = read(fd, h, sizeof(h));
	close(fd);
	if (n < 40 || memcmp(h, "bFLT", 4))
		return 0;
	/* (rev, entry, data_start, data_end, bss_end, stack, reloc_start,
	 * reloc_count, flags) */
	for (i = 0; i < 9; i++)
		v[i] = (unsigned long)h[4 * i + 4] << 24 | (unsigned long)h[4 * i + 5] << 16 |
		       h[4 * i + 6] << 8 | h[4 * i + 7];
	extra = v[4] - v[3] + v[5];
	if (v[7] * 4 > extra)
		extra = v[7] * 4;
	return pow2_up(v[3] - v[2] + extra + 512);	/* (and its arguments, on its stack) */
}

/* the largest piece free, the kept copies (but keep) deleted if it's
 * less than need */
static unsigned long room_have(unsigned long need, const char *keep)
{
	unsigned long b = block_largest();

	if (b >= need || !pfc_free_unused(keep))
		return b;
	return block_largest();
}

/* short: Free Memory offered (the app to start the run_ one) */
static void room_ask(unsigned long need, unsigned long have)
{
	char m[300], a[12], b[12];

	strcpy(room_loc, run_loc);
	strcpy(room_name, run_title);
	strcpy(room_arg, run_arg);
	put_num(a, need / 1024, 0)[0] = 0;
	put_num(b, have / 1024, 0)[0] = 0;
	m[0] = 0;
	cat(m, sizeof(m), "Not enough memory for \"", run_title, "\": it needs ", a,
	    " KB in one piece, and the largest free is ", b, " KB.\n",
	    "Free Memory starts the desktop again to make room", apps_open() ?
	    "; open apps and terminals will quit." : ".", (char *)0);
	alert(m, "Cancel", "Free Memory", room_ok);
}
#endif

static void ran_go(void);
static void again_after(void);

static void ran(const char *a, int ctx)
{
	char w[100], m[200];

	if (ok(a)) {			/* (its Wait box: the app's, if it starts) */
		pending_wait = run_wait;
		run_wait = NULL;
		ran_go();
		if (pending_wait)
			win_close(pending_wait);
		pending_wait = NULL;
		return;
	}
	if (run_wait)
		win_close(run_wait);
	run_wait = NULL;
	if (!ok(a)) {
		unlink(run_path);
		if (!run_retry && pfc_free_unused(NULL)) {	/* (room made: again) */
			char l[170];

			run_retry = 1;
			strcpy(l, run_loc);
			m[0] = 0;
			cat(m, sizeof(m), "Opening ", run_title, "...", (char *)0);
			run_wait = wait_open(m);
			hfs_ask(ran, 0, "c", l, run_path);
			return;
		}
		run_slot = -1;
		m[0] = 0;
		cat(m, sizeof(m), "\"", run_title, "\" couldn't be copied to the RAM disk to run (",
		    field(a, 2, w, sizeof(w)), ").", (char *)0);
		alert(m, "OK", NULL, NULL);
		again_after();
		return;
	}
	ran_go();
}

static int app_launch_pf(const char *path, const char *run);

/* its copy there: run */
static void ran_go1(void)
{
	char m[200];
	int slot = run_slot;

	run_slot = -1;
	if (is_app_file(run_path)) {	/* (one of the SDK's: its copy kept, or deleted as it ends) */
		struct stat st;
#ifdef ROOMCHECK
		/* (its data's piece: a second of it, the code's shared) */
		unsigned long need = app_data_need(run_path), have;

		if (need && (have = room_have(need, run_path)) < need && !again_run) {
			if (slot >= 0 && !pfc[slot].loc[0]) {	/* (the copy kept, for after) */
				strcpy(pfc[slot].loc, run_loc);
				strcpy(pfc[slot].path, run_path);
				pfc[slot].size = stat(run_path, &st) == 0 ? st.st_size : 0;
			} else if (slot < 0)
				unlink(run_path);
			room_ask(need, have);
			return;
		}
#endif

		if (slot >= 0 && !pfc[slot].loc[0]) {	/* (a new copy: kept) */
			strcpy(pfc[slot].loc, run_loc);
			strcpy(pfc[slot].path, run_path);
			pfc[slot].size = stat(run_path, &st) == 0 ? st.st_size : 0;
		}
		if (slot >= 0)
			pfc[slot].used = ++pfc_clock;
		app_arg = run_arg[0] ? run_arg : NULL;
#ifdef PROFILE		/* (the Lisa) */
		/*
		 * Short of memory, the copy is used up as the app starts (marked
		 * with the sticky bit): its code becomes the app's own memory,
		 * which the kernel can move and swap with it (the RAM disk's can
		 * be neither: fs/ramfs/file-nommu.c), and the copy's deleted. A
		 * second of it, or plenty of room, runs from the copy as before.
		 */
		{
			long fr = mem_free();

			if (fr >= 0 && fr < PFC_ROOMY && !pfc_busy(run_path) &&
			    stat(run_path, &st) == 0 && chmod(run_path, (st.st_mode & 07777) | S_ISVTX) == 0) {
				app_launch_pf(run_path, NULL);
				unlink(run_path);
				if (slot >= 0)
					pfc[slot].loc[0] = 0;
				run_arg[0] = 0;
				pfc_trim();
				return;
			}
		}
#endif
		if (app_launch_pf(run_path, slot >= 0 ? NULL : run_path) < 0 && slot < 0)
			unlink(run_path);
		run_arg[0] = 0;
		pfc_trim();
		return;
	}
	if (slot >= 0 && pfc[slot].loc[0])	/* (was an app's: no longer) */
		pfc[slot].loc[0] = 0;
	pfc_free_unused(NULL);		/* (a shell program: the room's its) */
	/* (deleted when its window closes: an rm here may find no room to start) */
	m[0] = 0;
	cat(m, sizeof(m), "'", run_path, "'; echo; echo '(press Return)'; read x", (char *)0);	/* (quoted: "Chuck-a Puck") */
	term_run = run_path;
	new_terminal_cmd(m, run_title);
	if (term_run) {			/* (no terminal) */
		unlink(run_path);
		term_run = NULL;
	}
}

static void ran_go(void)
{
	ran_go1();
	again_after();
}

/*
 * A program on the ProFile (loc: ProFile:folder:name), run: copied to the
 * RAM disk and run from there (an app as one, arg its argument: a document
 * to open). One at a time (its copy's on its way).
 */
static void pf_run(const char *loc, const char *name, const char *arg)
{
	char l[170] = "@0", n[12], m[100];
	struct stat st;
	int i;

	if (run_wait)			/* (another on its way: one at a time) */
		return;
	/* (loc "@N..." on drive N, else the apps disk's) */
	if (loc[0] == '@')
		l[0] = 0;
	else
		pf_at(l);
	cat(l, sizeof(l), loc, (char *)0);
	loc = l;
	run_title[0] = 0;
	strncpy(run_title, name, sizeof(run_title) - 1);
	run_arg[0] = 0;
	if (arg)
		strncpy(run_arg, arg, sizeof(run_arg) - 1);
	run_loc[0] = 0;
	strncpy(run_loc, loc, sizeof(run_loc) - 1);
	run_retry = 0;
	run_slot = -1;
	for (i = 0; i < NPFC; i++)	/* (its copy kept: run that) */
		if (pfc[i].loc[0] && !strcasecmp(pfc[i].loc, loc)) {
			struct stat ch;

			if (stat(pfc[i].path, &st) < 0) {
				pfc[i].loc[0] = 0;
				break;
			}
			/* (the shell's pfs changed the ProFile since it was made:
			 * it may be out of date, so a new copy) */
			if (stat("/tmp/.pfs-changed", &ch) == 0 && ch.st_mtime >= st.st_mtime) {
				pfc_drop(&pfc[i]);
				break;
			}
			strcpy(run_path, pfc[i].path);
			run_slot = i;
			ran_go();
			return;
		}
	for (i = 0; i < NPFC && run_slot < 0; i++)	/* a slot for its copy */
		if (!pfc[i].loc[0])
			run_slot = i;
	for (i = 0; i < NPFC && run_slot < 0; i++)	/* (or the oldest unused one's) */
		if (!pfc_busy(pfc[i].path) && (run_slot < 0 || pfc[i].used < pfc[run_slot].used))
			run_slot = i;
	if (run_slot >= 0)
		pfc_drop(&pfc[run_slot]);
	run_path[0] = 0;
	if (run_slot >= 0) {
		put_num(n, run_slot, 0)[0] = 0;
		cat(run_path, sizeof(run_path), "/tmp/.runc", n, "-", name, (char *)0);
	} else {			/* (every slot's in use: a copy of its own) */
		put_num(n, ++run_n, 0)[0] = 0;
		cat(run_path, sizeof(run_path), "/tmp/.run", n, "-", name, (char *)0);
	}
#ifdef ROOMCHECK
	{	/* (its copy's piece: the file's size, from the disk's listing) */
		int k = pf_find(name);
		unsigned long need = k >= 0 ? pow2_up(pf_size[k]) : 0, have;

		if (need && (have = room_have(need, NULL)) < need && !again_run) {
			run_slot = -1;
			room_ask(need, have);
			return;
		}
	}
#endif
	m[0] = 0;
	cat(m, sizeof(m), "Opening ", name, "...", (char *)0);
	run_wait = wait_open(m);
	hfs_ask(ran, 0, "c", l, run_path);
}

/* the ProFile's apps (its Applications folder's programs), read when it
 * mounts: for the Apps menu, Settings..., and apps that open others */

static int pf_find(const char *name);

/* (the apps the disk vol holds) */
static int pf_count(int vol)
{
	int i, n = 0;

	for (i = 0; i < npf; i++)
		n += pf_from[i] == vol;
	return n;
}

/* (ctx: the folder, 0 Applications, 1 Games; and the disk, times 16) */
static void pf_listed(const char *a, int ctx)
{
	char k[4], name[32];
	int dir = ctx & 15, vol = ctx >> 4;

	if (a[0] != 'e') {
		if (dir == 1 && dicons[vol].dim) {	/* (the last of them: the disk's ready) */
			dicons[vol].dim = 0;
			icon_changed(vol);
		}
#ifdef ROOMCHECK
		if (dir == 1)
			again_ready(vol);
#endif
		return;
	}
	if (npf == NPF)
		return;
	field(a, 1, k, sizeof(k));
	if (!nug_app_line(a, k))
		return;
	field(a, 5, name, sizeof(name));
	if (pf_find(name) >= 0)		/* (on both: the first's) */
		return;
	/* (the apps disk: the one with Applications, else any with apps) */
	if (dir == 0 || dicons[pf_vol].state != VS_HFS || !pf_count(pf_vol))
		pf_vol = vol;
	pf_dir[npf] = dir;
	pf_from[npf] = vol;
	{
		char sz[12];

		field(a, 4, sz, sizeof(sz));
		pf_size[npf] = atoi_(sz);
	}
	strcpy(pf_apps[npf++], name);
}

/* (the disk vol's apps out of the list) */
static void pf_drop(int vol)
{
	int i, k;

	for (i = k = 0; i < npf; i++)
		if (pf_from[i] != vol) {
			if (k != i) {
				strcpy(pf_apps[k], pf_apps[i]);
				pf_size[k] = pf_size[i];
				pf_dir[k] = pf_dir[i];
				pf_from[k] = pf_from[i];
			}
			k++;
		}
	npf = k;
}

/* (a disk's apps, as it mounts: the Plus's, from both drives' -- the
 * Apps floppy in one, the Games in the other, say) */
static void pf_apps_scan(int d)
{
	char loc[80] = "@0";
	int vol = 2 + d;

	pf_drop(vol);
	loc[1] = '0' + d;
	cat(loc, sizeof(loc), dicons[vol].name, ":Applications", (char *)0);
	hfs_ask(pf_listed, 0 | vol << 4, "l", loc, NULL);
	loc[2] = 0;			/* (and the games: no folder, no games) */
	cat(loc, sizeof(loc), dicons[vol].name, ":Games", (char *)0);
	hfs_ask(pf_listed, 1 | vol << 4, "l", loc, NULL);
}

/* a disk gone: its apps too; if it was the apps disk, the other drive's now */
static void pf_gone(int vol)
{
	int o = vol == 2 ? 3 : 2;

	pf_drop(vol);
	if (vol == pf_vol && o < NDICONS && dicons[o].state == VS_HFS)
		pf_vol = o;
}

/* an app's place: "@N" and its disk's Folder:Name */
static void pf_loc(int i, char *l, int n)
{
	l[0] = '@';
	l[1] = '0' + pf_from[i] - 2;
	l[2] = 0;
	cat(l, n, dicons[(int)pf_from[i]].name, ":", pf_dirs[(int)pf_dir[i]], ":", pf_apps[i], (char *)0);
}

/* "@N" and the apps disk's drive, for its locations */
static void pf_at(char *l)
{
	l[0] = '@';
	l[1] = '0' + pf_vol - 2;
	l[2] = 0;
}

/* the ProFile's app of that name: its index, else -1 (pf_has: there?) */
static int pf_find(const char *name)
{
	int i;

	for (i = 0; i < npf; i++)
		if (!strcasecmp(pf_apps[i], name))
			return i;
	return -1;
}

static int pf_has(const char *name)
{
	return pf_find(name) >= 0;
}

static void pf_app_open(const char *name)
{
	char loc[80];

	int i = pf_find(name);

	if (i < 0 || dicons[(int)pf_from[i]].state != VS_HFS) {
		char m[80];

		m[0] = 0;
#ifdef PROFILE
		cat(m, sizeof(m), "\"", name, "\" isn't on the " DISKNM ".", (char *)0);
#else
		cat(m, sizeof(m), "\"", name, "\" isn't on a disk in a drive.\nPut in the Applications disk.", (char *)0);
#endif
		alert(m, "OK", NULL, NULL);
		return;
	}
	pf_loc(i, loc, sizeof(loc));
	pf_run(loc, name, NULL);
}

/*
 * A text file opened: in NugEdit, the ProFile's (an app: copied to the
 * RAM disk and run as the ProFile's programs are, the document its
 * argument -- a Unix path, or ProFile:folder:name), if it's there; else
 * read in a terminal (more), as before.
 */
static void ed_open(const char *doc, int unix_, const char *title)
{
	char loc[80];

	if (pf_has("NugEdit") && dicons[(int)pf_from[pf_find("NugEdit")]].state == VS_HFS) {
		pf_loc(pf_find("NugEdit"), loc, sizeof(loc));
		pf_run(loc, "NugEdit", doc);
		return;
	}
	if (unix_)			/* (a Unix file: read where it is) */
		run_in_terminal("more ", doc, title);
	else {				/* (the ProFile's: a copy, to read) */
		char l[170] = "@0";

		strncpy(view_title, title, sizeof(view_title) - 1);
		unlink("/tmp/.view");
		cat(l, sizeof(l), doc, (char *)0);
		hfs_ask(viewed, 0, "c", l, "/tmp/.view");
	}
}

/* a picture (.pbm; a MacPaint document, .pntg or a Mac disk's typed
 * PNTG: typed) opened: in Scribble, the ProFile's, if it's there */
static int pic_open(const char *doc, const char *name, int typed)
{
	const char *dot = strrchr(name, '.');
	char loc[80];

	if (!typed && (!dot || (strcasecmp(dot, ".pbm")
#ifdef WALLPICS
				&& strcasecmp(dot + 1, wpt(T_PNTG))
#endif
				)))
		return 0;
	if (!pf_has("Scribble") ||
	    dicons[(int)pf_from[pf_find("Scribble")]].state != VS_HFS)
		return 0;
	pf_loc(pf_find("Scribble"), loc, sizeof(loc));
	pf_run(loc, "Scribble", doc);
	return 1;
}

/* a word processor's document (.docx, .doc, .odt, .rtf, .wri) opened: in
 * NugWrite -- /apps' (the 68030 Macs'), else the apps disk's */
static int wp_open(const char *doc, const char *name, int unix_)
{
	static const char *const ext[] = { ".docx", ".doc", ".odt", ".rtf", ".wri", NULL };
	const char *dot = strrchr(name, '.');
	int i;

	for (i = 0; ext[i] && (!dot || strcasecmp(dot, ext[i])); i++)
		;
	if (!ext[i])
		return 0;
	if (unix_ && access("/apps/NugWrite", X_OK) == 0) {
		app_arg = doc;
		app_launch("/apps/NugWrite", NULL);
		return 1;
	}
#ifdef APPDISK
	if (pf_has("NugWrite") && dicons[(int)pf_from[pf_find("NugWrite")]].state == VS_HFS) {
		char loc[80];

		pf_loc(pf_find("NugWrite"), loc, sizeof(loc));
		pf_run(loc, "NugWrite", doc);
		return 1;
	}
#endif
	return 0;
}

/* doc: a Unix path (unix 1) or ProFile:... */
static void edit_text(const char *doc, int unix_, const char *title)
{
	ed_open(doc, unix_, title);
}

/* what an earlier desktop left running there */
static void run_clean(void)
{
	DIR *d = opendir("/tmp");
	struct dirent *de;
	char p[80];

	if (!d)
		return;
	while ((de = readdir(d)))
		if (!strncmp(de->d_name, ".run", 4) && strlen(de->d_name) < 70) {
			strcpy(p, "/tmp/");
			strcat(p, de->d_name);
			unlink(p);
		}
	closedir(d);
}
#endif

static void mac_open_file(struct folder *f, struct item *it)
{
	char loc[170] = "@0", m[100];

#ifdef APPDISK
	if (it->kind == K_MACAPP) {
		char n[12];
#ifdef PROFILE
		const struct app *a = builtin(it->name);

		if (a) {		/* (one of ours, as a disk's own) */
			a->run();
			return;
		}
#endif
		(void)n;
		loc[1] = '0' + f->vol - 2;
		child_of(f->vol, loc + 2, f->path, it->name);
		pf_run(loc, it->name, NULL);
		return;
	}
	loc[1] = '0' + f->vol - 2;
	child_of(f->vol, loc + 2, f->path, it->name);
	if (pic_open(loc + 2, it->name, it->kind == K_FILE && it->sicon))
		return;
	if (wp_open(loc + 2, it->name, 0))
		return;
#endif
	if (it->kind != K_TEXT) {
		m[0] = 0;
#ifdef PROFILE
		cat(m, sizeof(m), "\"", it->name, "\" can't be opened.", (char *)0);
#else
		cat(m, sizeof(m), "\"", it->name, "\" is a Mac file: Nugget Linux can't open it.",
		    (char *)0);
#endif
		alert(m, "OK", NULL, NULL);
		return;
	}
	loc[1] = '0' + f->vol - 2;
	child_of(f->vol, loc + 2, f->path, it->name);
#ifdef EDITOR
	nugedit_open(f->vol - 2, loc + 2);
	return;
#endif
#ifdef PROFILE
	edit_text(loc + 2, 0, it->name);
	return;
#endif
	strncpy(view_title, it->name, sizeof(view_title) - 1);
	unlink("/tmp/.view");
	hfs_ask(viewed, 0, "c", loc, "/tmp/.view");
}
#else
static int ok(const char *a) { return 0; }
static void hold_drives(void) { }
static void release_drives(void) { }
static int mac_ready(void) { return 0; }
static void hfsd_stop(void) { }
static void mac_list(struct folder *f) { }
static void mac_open_file(struct folder *f, struct item *it) { }
#endif

/* ---- jobs: a command run, and what's done when it ends ---- */

#define NJOBS	2
static struct { pid_t pid; void (*k)(int ok); } jobs[NJOBS];

static int job_run(void (*k)(int ok), const char *prog, const char *a1, const char *a2,
		   const char *a3)
{
	int i;
	pid_t p;

	for (i = 0; i < NJOBS && jobs[i].pid; i++)
		;
	if (i == NJOBS)
		return -1;
	p = vfork();
	if (p == 0) {
		execl(prog, prog, a1, a2, a3, (char *)0);
		_exit(127);
	}
	if (p < 0)
		return -1;
	jobs[i].pid = p;
	jobs[i].k = k;
	return 0;
}

/* (the main loop: each child that's ended) */
static void job_reaped(pid_t p, int st)
{
	int i;

	for (i = 0; i < NJOBS; i++)
		if (jobs[i].pid == p) {
			void (*k)(int) = jobs[i].k;

			jobs[i].pid = 0;
			if (k)
				k(WIFEXITED(st) && WEXITSTATUS(st) == 0);
		}
}

/* a volume's windows read again (after a change) */
static void refresh_vol(int vol)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->vol == vol) {
			struct folder *f = wins[i]->data;

			f->n = 0;
			f->sel = -1;
			folder_load(f);
			clamp_scroll(wins[i]);
			win_redraw(wins[i]);
		}
}

/* a place, as hfsd takes it: a Unix path, or "@D" and a Mac path */
static void loc_of(int vol, const char *path, char *out)
{
	if (is_mac(vol)) {
		out[0] = '@';
		out[1] = '0' + vol - 2;
		strcpy(out + 2, path);
	} else
		strcpy(out, path);
}

#ifdef UNIXHD
/* (Nugget HD's folders the desktop needs: the apps' and the ROMs') */
static int hd_needs(const char *name)
{
	return !strcmp(name, "Applications") || !strcmp(name, "Games");
}
#endif

static int writable(int vol)
{
	return vol == 1 || HD0(vol) || (is_mac(vol) && dicons[vol].state == VS_HFS && !dicons[vol].locked);
}

/* ---- dragging icons: copy, move, delete (the Trash), eject ---- */

static struct drag {
	int active, moving;		/* pressed on an icon; and moved off it */
	int serial, item;		/* a folder's item (serial: its window), */
	int desk;			/* or a desktop icon (-1: not) */
	int x0, y0, ox, oy, lx, ly;	/* where it started; the outline's offset, where it is */
	int hl_desk, hl_serial, hl_item;	/* what's shown taking it */
	int keep;			/* (pressed on one of several selected: kept so,
					 * unless it's let go without a drag) */
	int box, bx, by;		/* (a box drawn on a folder's empty space, from) */
} drag = { 0 };

/* the drop being done (its steps answered one after another) */
static struct drop {
	int fvol, tvol, kind;
	char from[180], to[200], name[32];
	struct win *wait;
} dp;

static int drag_hl(void) { return drag.active ? drag.hl_desk : -1; }

#ifdef FINDER
static void drag_keep(void) { drag.keep = 1; }

static void drag_box(struct folder *f)
{
	drag_start(NULL, -1, -1);
	drag.serial = f->serial;
	drag.box = 1;
	drag.bx = mx;
	drag.by = my;
}
#endif

static void drag_start(struct win *w, int item, int desk)
{
	drag.active = 1;
	drag.moving = 0;
	drag.serial = w ? ((struct folder *)w->data)->serial : 0;
	drag.item = item;
	drag.desk = desk;
	drag.x0 = mx;
	drag.y0 = my;
	drag.hl_desk = -1;
	drag.hl_serial = 0;
	drag.hl_item = -1;
	drag.keep = drag.box = 0;
	if (w) {
		int x, y;

		item_pos(w, item, &x, &y);
		drag.ox = x + (CELLW - 32) / 2 - mx;
		drag.oy = y - my;
	} else if (desk >= 0) {
		drag.ox = dix(desk) + (DIW - 32) / 2 - mx;
		drag.oy = diy(desk) - my;
	}
}

/* the front folder window under x, y (or NULL), and the desktop icon */
static struct win *drop_window(int x, int y, int *desk)
{
	int i;

	*desk = -1;
	for (i = nwins - 1; i >= 0; i--)
		if (!wins[i]->tile && r_in(w_outer(wins[i]), x, y)) {
			struct win *w = wins[i], *from = drag.serial ? folder_by_serial(drag.serial) : NULL;

			if (w->ops != &folder_ops || !r_in(w_content(w), x, y))
				return NULL;
			/* (the Trash's window: as its icon, for anything but
			 * what's in it already -- shortcuts too, which go into
			 * no other window) */
			if (((struct folder *)w->data)->vol == TRASH &&
			    !(from && ((struct folder *)from->data)->vol == TRASH)) {
				*desk = TRASH;
				return NULL;
			}
			return w;
		}
	for (i = 0; i < NDICONS; i++)
		if (shown(i) && r_in(dicon_rect(i), x, y))
			*desk = i;
	return NULL;
}

static struct folder *drag_folder(void)
{
	struct win *w = drag.serial ? folder_by_serial(drag.serial) : NULL;

	return w ? w->data : NULL;
}


#ifdef FINDER
/* ---- several selected: Shift-click, or a box drawn on a folder's space ---- */


/* how many are selected in f (its picks and its one) */
static int sel_count(struct folder *f)
{
	int i, n = 0;

	for (i = 0; i < f->n; i++)
		if (f->items[i].picked || i == f->sel)
			n++;
	return n;
}

/* the picks of every folder but keep's, and the desktop's, cleared */
static void picks_clear_others(struct win *keep)
{
	int i, k;

	for (i = 0; i < nwins; i++)
		if (wins[i] != keep && wins[i]->ops->draw == folder_draw) {
			struct folder *f = wins[i]->data;

			for (k = 0; k < f->n; k++)
				if (f->items[k].picked) {
					f->items[k].picked = 0;
					folder_cell_redraw(wins[i], k);
				}
		}
	for (i = 0; i < NDICONS; i++)
		if (dpick >> i & 1) {
			dpick &= ~(1u << i);
			repaint(dicon_rect(i));
		}
}

static int dsel_count(void)
{
	int i, n = 0;

	for (i = 0; i < NDICONS; i++)
		if ((dpick >> i & 1) || i == dsel)
			n++;
	return n;
}

/* none picked anywhere (the one selected left as it is) */
static void picks_clear(void)
{
	int i, k;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops->draw == folder_draw) {
			struct folder *f = wins[i]->data;

			for (k = 0; k < f->n; k++)
				if (f->items[k].picked) {
					f->items[k].picked = 0;
					folder_cell_redraw(wins[i], k);
				}
		}
	for (i = 0; i < NDICONS; i++)
		if (dpick >> i & 1) {
			dpick &= ~(1u << i);
			repaint(dicon_rect(i));
		}
}

/*
 * A drop of several: each done in turn, as if dragged alone, the next once
 * the last is through (its disk's helper answered, its Wait box gone, no
 * question up). By name, as a folder's items move when it's read again.
 */
#ifdef MMUMAC
#define GRP_MAX	512
#else
#define GRP_MAX	48
#endif
static struct {
	int on, serial, n, next, x, y, confirmed;
	char (*names)[32];
	int desks[16], nd;
} grp;

static int grp_busy(void);

static void grp_start_now(void);

static void grp_trash_ok(int yes)
{
	if (!yes) {
		free(grp.names);
		grp.names = NULL;
		grp.on = 0;
		return;
	}
	grp.confirmed = 1;
	grp_start_now();
}

static void grp_start_now(void)
{
	grp.on = 1;
	grp.next = 0;
}

static void grp_step(void);
#endif

/* would the desktop icon take what's dragged? */
static int takes(int i)
{
	struct folder *f = drag_folder();

#ifdef FINDER
	if (i == TRASH && !f && drag.desk >= 5)	/* (a shortcut: taken away) */
		return 1;
#endif
	if (i == TRASH)			/* deletes a file, ejects a floppy */
#ifdef PROFILE
		return f ? f->vol != 0 && writable(f->vol) : 0;
#else
		return f ? (f->vol != 0 || HD0(f->vol)) && writable(f->vol) : is_mac(drag.desk);
#endif
	if (!f || i < 0)
		return 0;
	return writable(i) && i != drag.desk;
}

static void set_highlight(int desk, int serial, int item)
{
	struct win *w;

	if (desk != drag.hl_desk) {
		int was = drag.hl_desk;

		drag.hl_desk = desk;
		if (was >= 0)
			repaint(dicon_rect(was));
		if (desk >= 0)
			repaint(dicon_rect(desk));
	}
	if (serial != drag.hl_serial || item != drag.hl_item) {
		if (drag.hl_serial && (w = folder_by_serial(drag.hl_serial))) {
			((struct folder *)w->data)->hl = -1;
			folder_cell_redraw(w, drag.hl_item);
		}
		drag.hl_serial = serial;
		drag.hl_item = item;
		if (serial && (w = folder_by_serial(serial))) {
			((struct folder *)w->data)->hl = item;
			folder_cell_redraw(w, item);
		}
	}
}

#ifdef FINDER
/* the box being drawn, in the screen's terms (its window's content, at most) */
static struct rect box_rect(void)
{
	struct win *w = folder_by_serial(drag.serial);
	struct rect r = R(min(drag.bx, mx), min(drag.by, my), max(drag.bx, mx) + 1, max(drag.by, my) + 1);

	if (!drag.serial)		/* (the desktop's: below the menu bar) */
		return r_and(r, R(0, MBH, SW, SH));
	return w ? r_and(r, w_content(w)) : R(0, 0, 0, 0);
}
#endif

static void drag_moved(void)
{
	struct win *w;
	int desk, i = -1, x, y;

#ifdef FINDER
	if (drag.box) {
		struct rect b;

		if (!drag.moving) {
			if (mx - drag.x0 < 4 && drag.x0 - mx < 4 && my - drag.y0 < 4 && drag.y0 - my < 4)
				return;
			drag.moving = 1;
		} else
			outline(drag.lx, drag.ly, drag.ox, drag.oy);	/* (erased) */
		b = box_rect();
		drag.lx = b.x0;
		drag.ly = b.y0;
		drag.ox = b.x1 - b.x0;
		drag.oy = b.y1 - b.y0;
		outline(drag.lx, drag.ly, drag.ox, drag.oy);
		return;
	}
#endif
	if (!drag.moving) {
		if (mx - drag.x0 < 4 && drag.x0 - mx < 4 && my - drag.y0 < 4 && drag.y0 - my < 4)
			return;
		drag.moving = 1;
#ifdef FINDER
		ren.pend = 0;
#endif
	} else
		outline(drag.lx, drag.ly, 32, 32);	/* (erased) */
	/* what would take it, shown selected */
	w = drop_window(mx, my, &desk);
	if (w) {
		struct folder *f = w->data;

		i = hit_item(w, mx - w->x, my - w->y);
		if (i < 0 || f->items[i].kind != K_FOLDER || !drag.serial ||
		    (f->serial == drag.serial && i == drag.item) || !writable(f->vol))
			i = -1;
	} else if (!takes(desk))
		desk = -1;
	set_highlight(w ? -1 : desk, i >= 0 ? ((struct folder *)w->data)->serial : 0, i);
#ifdef COLOR8
	dock_file_moved();		/* (an app's: where in the Dock it'd go) */
#endif
	x = mx + drag.ox;
	y = my + drag.oy;
	outline(x, y, 32, 32);
	drag.lx = x;
	drag.ly = y;
}

/* the steps of a drop, as the answers come */
/*
 * After a copy, move or delete: the folders it changed read again, then
 * the Wait box gone and they drawn, once (the box going drew what was
 * under it, then each folder drew itself again, and the folder copied
 * from, which a copy doesn't change)
 */
static void after_change(int vol, int vol2)
{
	struct rect bb = R(SW, SH, 0, 0);
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &folder_ops) {
			struct folder *f = wins[i]->data;

			if (f->vol != vol && f->vol != vol2 && f->vol != TRASH)
				continue;
			f->n = 0;
			f->sel = -1;
			folder_load(f);
			clamp_scroll(wins[i]);
			if (!wins[i]->tile) {
				struct rect c = w_content(wins[i]);

				bb = R(min(bb.x0, c.x0), min(bb.y0, c.y0), max(bb.x1, c.x1), max(bb.y1, c.y1));
			}
		}
	if (dp.wait) {
		struct rect o = w_outer(dp.wait);

		win_remove(dp.wait);
		dp.wait = NULL;
		bb = R(min(bb.x0, o.x0), min(bb.y0, o.y0), max(bb.x1, o.x1), max(bb.y1, o.y1));
	}
	if (!r_empty(bb))
		repaint(bb);
}

static void drop_end(int ok_, const char *verb)
{
	char m[80];

	/* (a copy changes only where it went) */
	after_change(dp.tvol, !strcmp(verb, "copied") ? dp.tvol : dp.fvol);
	if (!ok_) {
		m[0] = 0;
		cat(m, sizeof(m), "It couldn't be ", verb, ".\nIs the disk full or locked?", (char *)0);
		alert(m, "OK", NULL, NULL);
	}
}

static void copied_job(int ok_) { drop_end(ok_, "copied"); }
static void copied(const char *a, int ctx)
{
#ifdef MACDISK
	if (is_mac(dp.tvol)) {		/* (written out) */
		char n[2] = { '0' + dp.tvol - 2, 0 };

		hfs_ask(NULL, 0, "f", n, NULL);
	}
#endif
	drop_end(ok(a), "copied");
}
static void moved(const char *a, int ctx) { drop_end(ok(a), "moved"); }

static void do_op(void)
{
	char lf[190], lt[210], m[60];

	loc_of(dp.fvol, dp.from, lf);
	loc_of(dp.tvol, dp.to, lt);
	if (dp.fvol == dp.tvol) {		/* within a disk: moved */
		if (!is_mac(dp.fvol)) {
			drop_end(rename(dp.from, dp.to) == 0, "moved");
			return;
		}
#ifdef MACDISK
		hfs_ask(moved, 0, "r", lf, lt);
#endif
		return;
	}
	m[0] = 0;
	cat(m, sizeof(m), "Copying ", dp.name, "...", (char *)0);
	dp.wait = wait_open(m);
#ifdef MACDISK
#ifdef PROFILE
	if (is_mac(dp.fvol) || is_mac(dp.tvol)) {	/* (pfs: only to or from it) */
#else
	if (mac_ready() || is_mac(dp.fvol) || is_mac(dp.tvol)) {
#endif
		hfs_ask(copied, 0, "c", lf, lt);
		return;
	}
#endif
	if (job_run(copied_job, "/bin/cp", "-R", dp.from, dp.to) < 0)
		drop_end(0, "copied");
}

static void deleted_end(int ok_)
{
	after_change(dp.fvol, dp.fvol);
	if (!ok_)
		alert("It couldn't all be deleted.", "OK", NULL, NULL);
}

static void deleted_job(int ok_) { deleted_end(ok_); }
static void deleted(const char *a, int ctx)
{
#ifdef MACDISK
	char n[2] = { '0' + dp.fvol - 2, 0 };

	hfs_ask(NULL, 0, "f", n, NULL);
#endif
	deleted_end(ok(a));
}

/* delete at (vol, path), then k */
static void delete_at(int vol, const char *path, void (*kj)(int), void (*kh)(const char *, int))
{
	char l[200];

	loc_of(vol, path, l);
#ifdef MACDISK
	if (is_mac(vol)) {
		hfs_ask(kh, 0, "x", l, NULL);
		return;
	}
#endif
	if (job_run(kj, "/bin/rm", "-rf", path, NULL) < 0)
		kj(0);
}

static void trash_ok(int yes)
{
	if (!yes)
		return;
	dp.wait = wait_open("Deleting...");
	delete_at(dp.fvol, dp.from, deleted_job, deleted);
}

/* the one there, deleted: now the copy or move */
static void replaced_job(int ok_)
{
	if (dp.wait)
		win_close(dp.wait);
	dp.wait = NULL;
	if (!ok_) {
		alert("The one there couldn't all be deleted.", "OK", NULL, NULL);
		refresh_vol(dp.tvol);
		return;
	}
	do_op();
}

static void replaced(const char *a, int ctx) { replaced_job(ok(a)); }

static void replace_ok(int yes)
{
	if (!yes)
		return;
	dp.wait = wait_open("Replacing...");
	delete_at(dp.tvol, dp.to, replaced_job, replaced);
}

/* is something already where it goes? */
static void there(int kind)
{
	char q[120];
	int n;

	if (!kind) {
		do_op();
		return;
	}
	if (dp.fvol == dp.tvol && !strcmp(dp.from, dp.to))
		return;			/* (itself) */
	n = strlen(dp.to);
	if (dp.fvol == dp.tvol && !strncmp(dp.from, dp.to, n) && (dp.from[n] == '/' || dp.from[n] == ':')) {
		alert("That folder holds what you're dragging:\nit can't be replaced by it.", "OK",
		      NULL, NULL);
		return;
	}
	q[0] = 0;
	cat(q, sizeof(q), "\"", dp.name, "\" is already there.\nReplace it?", (char *)0);
	alert(q, "Cancel", "Replace", replace_ok);
}

static void there_mac(const char *a, int ctx)
{
	there(a[2] == 'd' || a[2] == 'f');
}

#ifdef FINDER
/* ---- the Trash: what's put in it kept in its disk's .Trash, till it's emptied ---- */

/* how many in each: the RAM disk's, and each Mac disk's (the ProFile's;
 * on the Plus, a floppy in either drive) */
static int trash_ram, trash_mac[2];
#define trash_pf	(trash_mac[0] + trash_mac[1])
#ifdef PROFILE
#define TRASH_VOLS	1		/* (the ProFile) */
#else
#define TRASH_VOLS	2		/* (the Plus's two drives) */
#endif
/* (what goes in the Trash from vol is kept there: the RAM disk, and a Mac
 * disk in a drive -- either of the Plus's, not the first alone: from a hard
 * disk in the second, a file was deleted for good) */
#define KEEPS_TRASH(vol)	((vol) >= 1 && (vol) <= 1 + TRASH_VOLS)

static void trash_dir(int vol, char *out)
{
	if (vol == 1)
		strcpy(out, "/tmp/.Trash");
	else {
		strcpy(out, dicons[vol].name);
		strcat(out, ":.Trash");
	}
}

/* the Trash's icon: full or not */
static void trash_icon(void)
{
	int want = trash_ram + trash_pf ? I_TRASHFULL : I_TRASH;

	if (dicons[TRASH].icon != want) {
		dicons[TRASH].icon = want;
		repaint(dicon_rect(TRASH));
	}
}

static int trash_counting[2];

static void trash_listed(const char *a, int d)
{
	if (a[0] == 'e') {
		trash_counting[d]++;
		return;
	}
	trash_mac[d] = ok(a) ? trash_counting[d] : 0;
	trash_icon();
}

/* how many are in the Trash: the RAM disk's at once, the Mac disks' asked */
static void trash_look(void)
{
	DIR *d = opendir("/tmp/.Trash");
	struct dirent *de;
	char loc[60] = "@0";
	int v;

	trash_ram = 0;
	while (d && (de = readdir(d)))
		trash_ram += de->d_name[0] != '.';
	if (d)
		closedir(d);
	trash_icon();
	for (v = 0; v < TRASH_VOLS; v++) {
		trash_mac[v] = 0;
		if (dicons[2 + v].state == VS_HFS) {
			loc[1] = '0' + v;
			trash_dir(2 + v, loc + 2);
			trash_counting[v] = 0;
			hfs_ask(trash_listed, v, "l", loc, NULL);
		}
	}
	trash_icon();
}

/* (each drive's Trash listed: its items that drive's -- hfsd answers in
 * order, a listing's lines before the next's) */
static void trash_listed0(const char *a, int serial) { listed_vol = 2; listed(a, serial); }
static void trash_listed1(const char *a, int serial) { listed_vol = 3; listed(a, serial); }

/* the Trash's window: every disk's */
/*
 * A shortcut put in the Trash: a small file there (the RAM disk's Trash),
 * named as it is, holding what it opens -- "NUGSHORT", then its disk, kind,
 * icon and path, tab apart. Dragged back to the desktop, it's a shortcut
 * again; the Trash emptied, gone.
 */
#define SHORT_MAGIC	"NUGSHORT\t"
static int atoi_(const char *s);

/* path a trashed shortcut? its icon (and, d given, its fields into it), else -1 */
static int short_file(const char *path, struct dicon *d)
{
	char b[160], f[8][110];
	int fd = open(path, O_RDONLY), n, k = 0, j = 0, i;

	if (fd < 0)
		return -1;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	if (n < 9 || memcmp(b, SHORT_MAGIC, 9))
		return -1;
	b[n] = 0;
	for (i = 9; i <= n && k < 8; i++)
		if (b[i] == '\t' || b[i] == '\n' || !b[i]) {
			f[k++][j] = 0;
			j = 0;
		} else if (j < (int)sizeof(f[0]) - 1)
			f[k][j++] = b[i];
	if (k < 4)
		return -1;
	if (d) {
		d->tvol = atoi_(f[0]);
		d->tkind = atoi_(f[1]);
		d->icon = atoi_(f[2]);
		strncpy(d->tpath, f[3], sizeof(d->tpath) - 1);
	}
	return atoi_(f[2]);
}

static void trash_load(struct folder *f)
{
	DIR *d = opendir("/tmp/.Trash");
	struct dirent *de;
	struct stat st;
	char full[170], loc[60] = "@0";
	int v;

	while (d && (de = readdir(d))) {
		struct item *it;

		if (de->d_name[0] == '.')
			continue;
		child(full, "/tmp/.Trash", de->d_name);
		if (lstat(full, &st) < 0)
			continue;
		{
			int sicon = short_file(full, NULL);

			it = add_item(f, de->d_name, sicon >= 0 ? K_SHORT : S_ISDIR(st.st_mode) ?
				      K_FOLDER : st.st_mode & 0111 ? K_APP : is_text(full, &st) ? K_TEXT :
				      K_FILE);
			if (!it)
				break;
			if (sicon >= 0)
				it->sicon = sicon;
		}
		it->vol = 1;
		if (!S_ISDIR(st.st_mode))
			it->size = st.st_size;
	}
	if (d)
		closedir(d);
	sort_items(f);
	for (v = 0; v < TRASH_VOLS; v++)
		if (dicons[2 + v].state == VS_HFS) {
			loc[1] = '0' + v;
			trash_dir(2 + v, loc + 2);
			f->loading = 1;
			hfs_ask(v ? trash_listed1 : trash_listed0, f->serial, "l", loc, NULL);
		}
}

static void trashed(const char *a, int vol)
{
	if (!ok(a)) {
		char w[80], m[120];

		m[0] = 0;
		cat(m, sizeof(m), "It couldn't be put in the Trash (", field(a, 2, w, sizeof(w)), ").",
		    (char *)0);
		alert(m, "OK", NULL, NULL);
	}
	after_change(vol, vol);
	trash_look();
}

/* dp's file to its disk's Trash (one of the same name there before it: out) */
static void to_trash(void)
{
	char to[180], lf[190], lt[190];

	if (!writable(dp.fvol)) {
		alert("That disk is locked: nothing on it can be changed.", "OK", NULL, NULL);
		return;
	}
	{				/* (the ProFile's folders the desktop needs) */
		char *c = strchr(dp.from, ':');

		if ((dp.fvol == pf_vol || pf_count(dp.fvol)) && c && !strchr(c + 1, ':') &&
		    (!strcmp(c + 1, "Applications") || !strcmp(c + 1, "Games") ||
		     !strcmp(c + 1, "NugPrefs"))) {
			alert("The desktop needs this folder: it can't go in the Trash.", "OK", NULL, NULL);
			return;
		}
	}
	trash_dir(dp.fvol, to);
	if (dp.fvol == 1) {
		struct stat st;
		int n = 2;

		mkdir(to, 0755);
		child(to, "/tmp/.Trash", dp.name);
		while (lstat(to, &st) == 0 && n < 100) {	/* (as the Mac: "name 2") */
			char nn[40], k[8];

			put_num(k, n++, 0)[0] = 0;
			nn[0] = 0;
			cat(nn, sizeof(nn), dp.name, " ", k, (char *)0);
			child(to, "/tmp/.Trash", nn);
		}
		trashed(rename(dp.from, to) == 0 ? "r\tok" : "r\terr\tit couldn't be moved", 1);
		return;
	}
	loc_of(dp.fvol, to, lt);
	hfs_ask(NULL, 0, "k", lt, NULL);
	{
		char in[180];

		child_of(dp.fvol, in, to, dp.name);
		loc_of(dp.fvol, in, lt);
	}
	hfs_ask(NULL, 0, "x", lt, NULL);
	loc_of(dp.fvol, dp.from, lf);
	hfs_ask(trashed, dp.fvol, "r", lf, lt);
}

static int trash_full(void) { return trash_ram + trash_pf > 0; }
/* a folder and all in it deleted, here (no rm: starting one can find no room) */
static int rm_tree(const char *path, int depth)
{
	struct stat st;
	DIR *d;
	struct dirent *de;
	int bad = 0;

	if (lstat(path, &st) < 0)
		return 0;
	if (!S_ISDIR(st.st_mode))
		return unlink(path);
	if (depth > 8 || !(d = opendir(path)))
		return -1;
	while ((de = readdir(d))) {
		char sub[180];		/* (on the stack: 8 deep at most) */

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (strlen(path) + strlen(de->d_name) + 2 > sizeof(sub)) {
			bad = -1;
			continue;
		}
		child(sub, path, de->d_name);
		if (rm_tree(sub, depth + 1) < 0)
			bad = -1;
		else
			rewinddir(d);	/* (the listing changed under it) */
	}
	closedir(d);
	return rmdir(path) < 0 ? -1 : bad;
}

static void emptied_ram(int ok_)
{
	if (!ok_)
		alert("Some of the RAM disk's Trash couldn't be deleted.", "OK", NULL, NULL);
	after_change(1, 1);
	trash_look();
}
static void emptied_pf(const char *a, int vol) { after_change(vol, vol); trash_look(); }

static void empty_ok(int yes)
{
	char loc[60] = "@0";
	int v;

	if (!yes)
		return;
	if (trash_ram)
		emptied_ram(rm_tree("/tmp/.Trash", 0) == 0);
	for (v = 0; v < TRASH_VOLS; v++)
		if (trash_mac[v] && dicons[2 + v].state == VS_HFS) {
			loc[1] = '0' + v;
			trash_dir(2 + v, loc + 2);
			hfs_ask(emptied_pf, 2 + v, "x", loc, NULL);
		}
}

static void empty_trash(void)
{
	char m[100], k[12];

	put_num(k, trash_ram + trash_pf, 0)[0] = 0;
	m[0] = 0;
	cat(m, sizeof(m), "Permanently delete what's in the Trash (", k,
	    trash_ram + trash_pf == 1 ? " item" : " items", ")?", (char *)0);
	alert(m, "Cancel", "Empty Trash", empty_ok);
}

static int over_win(int x, int y)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (!wins[i]->tile && r_in(w_outer(wins[i]), x, y))
			return 1;
	return 0;
}

static void prefs_save(void);

/* desktop icon i to x, y (its cell's corner), kept */
static void desk_move(int i, int x, int y)
{
	struct rect was = dicon_rect(i);

	x = max(0, min(x, SW - DIW));
	y = max(MBH + 2, min(y, SH - DIH));
	if (x == dix(i) && y == diy(i))
		return;
	dicons[i].x = x;
	dicons[i].y = y;
	repaint(was);
	repaint(dicon_rect(i));
	prefs_save();
}

/*
 * View > Arrange: the desktop's icons back in order. The disks and the
 * Trash where they start; the shortcuts in columns to their left.
 */
static void desk_arrange(void)
{
	int i, k = 0, rows = (SH - DIH - 26) / 58 + 1;

	for (i = 0; i < NDICONS; i++) {
		if (i >= 5 && dicons[i].state != VS_SHORT)
			continue;
		dicons[i].x = i < 5 ? DIX : DIX - DIW * (1 + k / rows);
		dicons[i].y = i < 5 ? desk_y(i) : 26 + (k % rows) * 58;
		if (i >= 5)
			k++;
	}
	repaint(R(0, MBH, SW, SH));
	prefs_save();
}

static int item_icon(const struct item *it);

/* a shortcut to item it of folder f, at x, y: a desktop icon that opens it */
static void short_make(struct folder *f, struct item *it, int x, int y)
{
	struct dicon *d;
	int i;

	for (i = 5; i < NDICONS && dicons[i].state == VS_SHORT; i++)
		;
	if (i == NDICONS) {
		alert("There's no room for more shortcuts on the desktop.\nDrag one to the Trash first.",
		      "OK", NULL, NULL);
		return;
	}
	d = &dicons[i];
	memset(d, 0, sizeof(*d));
	strcpy(d->name, it->name);
	d->tvol = f->vol;
	d->tkind = it->kind;
	child_of(f->vol, d->tpath, f->path, it->name);
	d->icon = item_icon(it);
	d->state = VS_SHORT;
	d->x = dicons[0].x;		/* (then where it was let go) */
	d->y = dicons[0].y;
	desk_move(i, x, y);
	repaint(dicon_rect(i));
}
#endif

static void do_drop(void)
{
	struct folder *f = drag_folder();
	struct win *w;
	int desk, n;
	struct stat st;
	char todir[180];
#ifdef MACDISK
	char l[200];
#endif

	w = drop_window(mx, my, &desk);
#ifdef FINDER
	if (!f && drag.desk >= 5 && desk == TRASH) {	/* a shortcut: in the Trash */
		struct dicon *s = &dicons[drag.desk];
		char to[80], line[180], k[8], *q;
		struct stat st;
		int n = 2, fd;

		mkdir("/tmp/.Trash", 0755);
		child(to, "/tmp/.Trash", s->name);
		while (lstat(to, &st) == 0 && n < 100) {	/* (as the Mac: "name 2") */
			char nn[40];

			put_num(k, n++, 0)[0] = 0;
			nn[0] = 0;
			cat(nn, sizeof(nn), s->name, " ", k, (char *)0);
			child(to, "/tmp/.Trash", nn);
		}
		q = put_str(line, SHORT_MAGIC);
		q = put_num(q, s->tvol, 0);
		*q++ = '\t';
		q = put_num(q, s->tkind, 0);
		*q++ = '\t';
		q = put_num(q, s->icon, 0);
		*q++ = '\t';
		q = put_str(q, s->tpath);
		*q++ = '\n';
		if ((fd = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0 ||
		    write(fd, line, q - line) != q - line) {
			if (fd >= 0)
				close(fd);
			unlink(to);
			alert("It couldn't be put in the Trash (the RAM disk is full).", "OK", NULL, NULL);
			return;
		}
		close(fd);
		dicons[drag.desk].state = VS_EMPTY;
#ifdef APPDISK
		pf_gone(drag.desk);
#endif
		repaint(dicon_rect(drag.desk));
		dsel = -1;
		prefs_save();
		after_change(1, 1);		/* (the Trash's window, if it's open) */
		trash_look();
		return;
	}
	/* a shortcut in the Trash: back on the desktop, and only there */
	if (f && f->vol == TRASH && f->items[drag.item].kind == K_SHORT) {
		char from[80];
		struct dicon *d;
		int i;

		if (w || desk >= 0 || over_win(mx, my)) {
			if (!(desk == TRASH && !w))
				alert("A shortcut goes back on the desktop: drag it there.", "OK", NULL, NULL);
			return;
		}
		for (i = 5; i < NDICONS && dicons[i].state == VS_SHORT; i++)
			;
		if (i == NDICONS) {
			alert("There's no room for more shortcuts on the desktop.", "OK", NULL, NULL);
			return;
		}
		child(from, "/tmp/.Trash", f->items[drag.item].name);
		d = &dicons[i];
		memset(d, 0, sizeof(*d));
		if (short_file(from, d) < 0)
			return;
		strncpy(d->name, f->items[drag.item].name, sizeof(d->name) - 1);
		d->state = VS_SHORT;
		d->x = dicons[0].x;
		d->y = dicons[0].y;
		unlink(from);
		desk_move(i, mx + drag.ox - (DIW - 32) / 2, my + drag.oy);
		repaint(dicon_rect(i));
		after_change(1, 1);
		trash_look();
		return;
	}
	if (!f && drag.desk >= 0 && !w && desk < 0 && !over_win(mx, my)) {	/* moved */
		desk_move(drag.desk, mx + drag.ox - (DIW - 32) / 2, my + drag.oy);
		return;
	}
	if (f && f->vol != TRASH && !w && desk < 0 && !over_win(mx, my)) {	/* a shortcut to it */
		short_make(f, &f->items[drag.item], mx + drag.ox - (DIW - 32) / 2, my + drag.oy);
		return;
	}
#endif
	if (!f) {			/* a floppy dragged: to the Trash, ejected */
#ifdef MACDISK
		if (desk == TRASH && is_mac(drag.desk))
			eject(drag.desk);
#endif
		return;
	}
	if (!w && desk < 0)
		return;
	memset(&dp, 0, sizeof(dp));
	dp.fvol = f->vol;
	strncpy(dp.name, f->items[drag.item].name, sizeof(dp.name) - 1);
	dp.kind = f->items[drag.item].kind;
	child_of(f->vol, dp.from, f->path, dp.name);
#ifdef FINDER
	if (f->vol == TRASH) {		/* (from the Trash: from where it really is) */
		char td[60];

		dp.fvol = f->items[drag.item].vol;
		trash_dir(dp.fvol, td);
		child_of(dp.fvol, dp.from, td, dp.name);
	}
	if ((!w && desk == TRASH) || (w && ((struct folder *)w->data)->vol == TRASH)) {
		if (f->vol == TRASH)
			return;			/* (in the Trash already) */
		if (KEEPS_TRASH(dp.fvol)) {	/* the RAM disk's, a Mac disk's: kept */
			to_trash();
			return;
		}
	}
#endif
	if (!w && desk == TRASH) {
		dp.tvol = dp.fvol;
#ifdef UNIXHD
		if (HD0(dp.fvol) && !strncmp(dp.from, "/hd/", 4) && !strchr(dp.from + 4, '/') &&
		    hd_needs(dp.from + 4)) {
			alert("The desktop needs this folder: it can't go in the Trash.", "OK", NULL, NULL);
			return;
		}
#endif
		if (!writable(dp.fvol)) {
			alert(dp.fvol == 0 ? "The " SYSNM " disk can't be changed." :
			      "That disk is locked: nothing on it can be changed.", "OK", NULL, NULL);
			return;
		}
		{
			char q[120];

			q[0] = 0;
			if (dp.kind == K_FOLDER)
				cat(q, sizeof(q), "Permanently delete the folder \"", dp.name,
				    "\"\nand everything in it?", (char *)0);
			else
				cat(q, sizeof(q), "Permanently delete \"", dp.name, "\"?", (char *)0);
#ifdef FINDER
			if (grp.on && grp.confirmed) {	/* (asked once, for all of them) */
				trash_ok(1);
				return;
			}
#endif
			alert(q, "Cancel", "Delete", trash_ok);
		}
		return;
	}
	/* the folder it goes in: one in a window, the window's, or a disk's */
	if (w) {
		struct folder *tf = w->data;
		int i = hit_item(w, mx - w->x, my - w->y);

		dp.tvol = tf->vol;
		if (i >= 0 && tf->items[i].kind == K_FOLDER && !(tf == f && i == drag.item))
			child_of(tf->vol, todir, tf->path, tf->items[i].name);
		else
			strcpy(todir, tf->path);
	} else {
		dp.tvol = desk;
		if (desk == TRASH || (is_mac(desk) && dicons[desk].state != VS_HFS))
			return;
		if (is_mac(desk)) {
			strcpy(todir, dicons[desk].name);
			strcat(todir, ":");
		} else
			strcpy(todir, dicons[desk].path);
	}
	if (dp.tvol == dp.fvol && !strcmp(todir, f->path))
		return;			/* dropped where it was */
	if (!writable(dp.tvol)) {
#ifdef PROFILE
		alert(dp.tvol == 0 ? "The " SYSNM " disk can't be changed.\nUse the RAM disk or the " DISKNM "." :
#else
		alert(dp.tvol == 0 ? "The " SYSNM " disk can't be changed.\nUse the RAM disk or a floppy." :
#endif
		      "That disk is locked: nothing can be put on it.", "OK", NULL, NULL);
		return;
	}
	child_of(dp.tvol, dp.to, todir, dp.name);
	n = strlen(dp.to);
	if (dp.tvol == dp.fvol && !strncmp(dp.to, dp.from, strlen(dp.from)) &&
	    (dp.to[strlen(dp.from)] == '/' || dp.to[strlen(dp.from)] == ':')) {
		alert("A folder can't go inside itself.", "OK", NULL, NULL);
		return;
	}
	(void)n;
	if (is_mac(dp.tvol)) {
#ifdef MACDISK
		loc_of(dp.tvol, dp.to, l);
		hfs_ask(there_mac, 0, "s", l, NULL);
#endif
		return;
	}
	there(lstat(dp.to, &st) == 0);
}

#ifdef FINDER
/* the box let go: what it touches selected */
static void box_select(void)
{
	struct win *w = folder_by_serial(drag.serial);
	struct folder *f;
	struct rect b = R(drag.lx, drag.ly, drag.lx + drag.ox, drag.ly + drag.oy);
	int i, x, y;

	if (!drag.serial) {		/* the desktop's: its icons the box touches */
		for (i = 0; i < NDICONS; i++)
			if (shown(i) && !r_empty(r_and(b, dicon_rect(i)))) {
				dpick |= 1u << i;
				if (dsel < 0)
					dsel = i;
				repaint(dicon_rect(i));
			}
		return;
	}
	if (!w)
		return;
	f = w->data;
	for (i = 0; i < f->n; i++) {
		struct rect c;

		item_pos(w, i, &x, &y);
		c = f->list ? R(w->x, y, w->x + w->w - SBW, y + LROW) : R(x, y, x + CELLW, y + CELLH);
		if (!r_empty(r_and(b, c))) {
			f->items[i].picked = 1;
			if (f->sel < 0)
				f->sel = i;
		}
	}
	win_redraw(w);
}

/* a drop of several (a folder's, or the desktop's): begun */
static void grp_begin(void)
{
	struct folder *f = drag_folder();
	struct win *w;
	int desk, i, k;

	w = drop_window(mx, my, &desk);
	if (!drag.serial) {			/* the desktop's: to the Trash, or moved */
		int dx = mx - drag.x0, dy = my - drag.y0, one = drag.desk;

		for (i = 0; i < NDICONS; i++) {
			if (!((dpick >> i & 1) || i == dsel) || !shown(i))
				continue;
			if (!w && desk == TRASH && i != TRASH) {
				drag.desk = i;
				do_drop();
			} else if (!w && desk < 0 && !over_win(mx, my))
				desk_move(i, dix(i) + dx, diy(i) + dy);
		}
		drag.desk = one;
		if (w || (desk >= 0 && desk != TRASH)) {	/* (onto a disk, a window: the one) */
			drag.desk = one;
			do_drop();
		}
		picks_clear();
		dsel = -1;
		return;
	}
	if (!f)
		return;
	/* onto the desktop itself: a shortcut to each, where each was dragged
	 * (one at a time, the next was dropped on the last's new icon -- a
	 * disk's, to it: "That disk is locked") */
	if (f->vol != TRASH && !w && desk < 0 && !over_win(mx, my)) {
		struct win *fw = folder_by_serial(drag.serial);
		int x0, y0;

		if (!fw)
			return;
		item_pos(fw, drag.item, &x0, &y0);
		for (i = 0; i < f->n; i++)
			if ((f->items[i].picked || i == f->sel) && f->items[i].kind != K_SHORT) {
				int x, y, k;

				for (k = 5; k < NDICONS && dicons[k].state == VS_SHORT; k++)
					;
				if (k == NDICONS) {	/* (full: said once) */
					alert("There's no room for more shortcuts on the desktop.\n"
					      "Drag one to the Trash first.", "OK", NULL, NULL);
					break;
				}
				item_pos(fw, i, &x, &y);
				short_make(f, &f->items[i], mx + drag.ox - (DIW - 32) / 2 + x - x0,
					   my + drag.oy + y - y0);
			}
		return;
	}
	free(grp.names);
	grp.names = malloc(GRP_MAX * sizeof(grp.names[0]));
	if (!grp.names) {
		do_drop();			/* (no room: the one) */
		return;
	}
	for (i = k = 0; i < f->n && k < GRP_MAX; i++)
		if (f->items[i].picked || i == f->sel)
			strcpy(grp.names[k++], f->items[i].name);
	grp.n = k;
	grp.serial = drag.serial;
	grp.x = mx;
	grp.y = my;
	grp.confirmed = 0;
	/* deleted for good, not kept in the Trash (as do_drop asks): asked once */
	if (!w && desk == TRASH && f->vol != TRASH && !KEEPS_TRASH(f->vol) && writable(f->vol)) {
		char q[80], nb[8];

		put_num(nb, k, 0)[0] = 0;
		q[0] = 0;
		cat(q, sizeof(q), "Permanently delete these ", nb, " items?", (char *)0);
		alert(q, "Cancel", "Delete", grp_trash_ok);
		return;
	}
	grp_start_now();
}

static int grp_busy(void)
{
	int i;

	if (hq_n || dp.wait || (nwins && wins[nwins - 1]->ops == &alert_ops))
		return 1;
	for (i = 0; i < NJOBS; i++)
		if (jobs[i].pid)
			return 1;
	return 0;
}

/* each loop: the next of several dropped, once the last's through */
static void grp_step(void)
{
	struct win *w;
	struct folder *f;
	int i, sx, sy;

	if (!grp.on || grp_busy())
		return;
	w = folder_by_serial(grp.serial);
	if (!w || grp.next >= grp.n) {
		free(grp.names);
		grp.names = NULL;
		grp.on = grp.confirmed = 0;
		return;
	}
	f = w->data;
	for (i = 0; i < f->n && strcmp(f->items[i].name, grp.names[grp.next]); i++)
		;
	grp.next++;
	if (i == f->n)				/* (gone meanwhile) */
		return;
	sx = mx, sy = my;
	mx = grp.x, my = grp.y;
	drag.serial = grp.serial;
	drag.item = i;
	drag.desk = -1;
	do_drop();
	mx = sx, my = sy;
}
#endif

static void drag_up(void)
{
	int was = drag.moving;


	drag.active = 0;
#ifdef FINDER
	if (drag.box) {			/* a box drawn: what it touches selected */
		drag.box = 0;
		if (was) {
			outline(drag.lx, drag.ly, drag.ox, drag.oy);
			box_select();
		}
		return;
	}
	if (!was) {
		if (drag.keep) {	/* one of several, let go: it alone selected */
			picks_clear();
			select_only(drag.serial ? folder_by_serial(drag.serial) : NULL,
				    drag.serial ? drag.item : -1, drag.serial ? -1 : drag.desk);
		}
		return;
	}
#else
	if (!was)
		return;
#endif
	outline(drag.lx, drag.ly, 32, 32);
	set_highlight(-1, 0, -1);
#ifdef COLOR8
	if (dock_file_drop())		/* (an app's, on the Dock: put there) */
		return;
#endif
#ifdef FINDER
	{
		struct folder *f = drag_folder();

		if ((f && sel_count(f) > 1) || (!drag.serial && dsel_count() > 1)) {
			grp_begin();
			return;
		}
	}
#endif
	do_drop();
}

#ifdef FINDER
/* ---- renaming in place ---- */

#define REN_W	150		/* (the most the box is redrawn across) */

static int ren_where(int *cx, int *y, int *left);
static int ren_wide;		/* (the widest the box has been: all of it redrawn,
				 * a long name's edges too, as it shrinks) */

/* the box: the name typed so far, a caret after it; centered at cx (or
 * from cx, left), its top at y */
static void ren_box(int cx, int y, int left)
{
	int w = max(str_w(ren.buf) + 8, 30), x = left ? cx : cx - w / 2;

	if (w + 4 > ren_wide)
		ren_wide = w + 4;

	fill(x, y, x + w, y + font_h + 3, WHITE);
	rect(x, y, w, font_h + 3, BLACK);
	tbox_draw(&ren.f, x + 4, y + 1, w - 6, 1);	/* (the selection, or the caret) */
}

/* its text's left */
static int ren_x(void)
{
	int cx, y, left, w = max(str_w(ren.buf) + 8, 30);

	if (!ren_where(&cx, &y, &left))
		return 0;
	return (left ? cx : cx - w / 2) + 4;
}

/* where the box is: center (or left), top; 0 if it isn't shown */
static int ren_where(int *cx, int *y, int *left)
{
	*left = 0;
	if (ren.serial) {
		struct win *w = folder_by_serial(ren.serial);
		struct folder *f;
		int x;

		if (!w || w->tile)
			return 0;
		f = w->data;
		if (ren.item >= f->n)
			return 0;
		item_pos(w, ren.item, &x, y);
		if (f->list) {
			*cx = x + LNAME - 3;
			*y -= 1;
			*left = 1;
		} else {
			*cx = x + CELLW / 2;
			*y += 34;
		}
		return 1;
	}
	*cx = dix(ren.desk) + DIW / 2;
	*y = diy(ren.desk) + 34;
	return 1;
}

static void ren_redraw(void)
{
	int cx, y, left, w = max(REN_W, ren_wide);

	if (ren_where(&cx, &y, &left))
		repaint(R(left ? cx : cx - w / 2, y, (left ? cx : cx - w / 2) + w,
			  y + 2 * (font_h + 1) + 2));
}

static int ren_hit(int x, int y)
{
	int cx, ty, left, w = max(str_w(ren.buf) + 8, 30);

	if (!ren_where(&cx, &ty, &left))
		return 0;
	if (!left)
		cx -= w / 2;
	return x >= cx && x < cx + w && y >= ty && y < ty + font_h + 3;
}

static void ren_start(void)
{
	const char *name = NULL;

	if (ren.serial) {
		struct win *w = folder_by_serial(ren.serial);
		struct folder *f = w ? w->data : NULL;

		if (!f || f->sel != ren.item || ren.item >= f->n || (f->vol == 0 && !HD0(0)) || f->vol == TRASH)
			return;			/* (Nugget's can't be changed; the Trash's, no) */
		name = f->items[ren.item].name;
#ifdef UNIXHD
		if (HD0(f->vol) && !strcmp(f->path, "/hd") && hd_needs(name)) {
			alert("Unable to rename this item.", "OK", NULL, NULL);
			return;
		}
#endif
		/* (the ProFile's folders the desktop looks for by name) */
		if ((f->vol == pf_vol || pf_count(f->vol)) && strchr(f->path, ':') == f->path + strlen(f->path) - 1 &&
		    (!strcmp(name, "Applications") || !strcmp(name, "Games") ||
		     !strcmp(name, "NugPrefs"))) {
			alert("Unable to rename this item.", "OK", NULL, NULL);
			return;
		}
	} else {
#ifdef PROFILE
		if (dsel != ren.desk || (ren.desk == 2 && dicons[2].state != VS_HFS))
			return;
#else
		if (dsel != ren.desk || is_mac(ren.desk))	/* (hfsd can't rename a floppy) */
			return;
#endif
		name = dicons[ren.desk].name;
	}
	strncpy(ren.buf, name, sizeof(ren.buf) - 1);
	ren.buf[sizeof(ren.buf) - 1] = 0;
	nf_init(&ren.f, ren.buf, sizeof(ren.buf));
	ren.f.a = 0;			/* (all of it selected: a key replaces it) */
	ren_wide = 0;
	ren.on = 1;
	ren.drag = 0;
	ren_redraw();
}

static void ren_tick(void)
{
	if (ren.pend && !button && now_ms() >= ren.at) {
		ren.pend = 0;
		ren_start();
	}
}

static void prefs_save(void);
static void ren_vol_done(const char *a, int ctx);
static void ren_file_done(const char *a, int vol);

/* the typing over: the name taken (keep), or not */
static void ren_end(int keep)
{
	char name[32];

	if (!ren.on)
		return;
	ren.on = 0;
	strcpy(name, ren.buf);
	ren_redraw();
	if (!keep || !name[0])
		return;
	if (!ren.serial) {			/* a disk */
		if (!strcmp(name, dicons[ren.desk].name))
			return;
		if (ren.desk == 2) {		/* the ProFile's own name (pfs) */
			hfs_ask(ren_vol_done, 0, "n", name, NULL);
			strcpy(ren.buf, name);
			return;
		}
		strcpy(dicons[ren.desk].name, name);	/* (Nugget's, the RAM disk's: ours) */
		repaint(dicon_rect(ren.desk));
		prefs_save();
		return;
	}
	{
		struct win *w = folder_by_serial(ren.serial);
		struct folder *f = w ? w->data : NULL;
		char from[180], to[180], lf[190], lt[190];
		struct stat st;

		if (!f || ren.item >= f->n || !strcmp(name, f->items[ren.item].name))
			return;
		child_of(f->vol, from, f->path, f->items[ren.item].name);
		child_of(f->vol, to, f->path, name);
		if (is_mac(f->vol)) {
			loc_of(f->vol, from, lf);
			loc_of(f->vol, to, lt);
			hfs_ask(ren_file_done, f->vol, "r", lf, lt);
			return;
		}
		if (lstat(to, &st) == 0)
			alert("That name is taken: there's one there already.", "OK", NULL, NULL);
		else if (rename(from, to) < 0)
			alert("It couldn't be renamed.", "OK", NULL, NULL);
		after_change(f->vol, f->vol);
	}
}

static void ren_file_done(const char *a, int vol)
{
	if (!ok(a)) {
		char w[80], m[120];

		m[0] = 0;
		cat(m, sizeof(m), "It couldn't be renamed (", field(a, 2, w, sizeof(w)), ").", (char *)0);
		alert(m, "OK", NULL, NULL);
	}
	after_change(vol, vol);
}

/* the ProFile renamed: its name in the folders open on it too */
static void ren_vol_done(const char *a, int ctx)
{
	int i, n = strlen(dicons[2].name);

	if (!ok(a)) {
		alert("The " DISKNM " couldn't be renamed.", "OK", NULL, NULL);
		return;
	}
	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &folder_ops) {
			struct folder *f = wins[i]->data;
			char p[120];

			if (f->vol != 2 || strncmp(f->path, dicons[2].name, n) || f->path[n] != ':')
				continue;
			strcpy(p, ren.buf);
			strncat(p, f->path + n, sizeof(p) - strlen(p) - 1);
			strcpy(f->path, p);
			if (!strcmp(wins[i]->title, dicons[2].name)) {
				strncpy(wins[i]->title, ren.buf, sizeof(wins[i]->title) - 1);
				if (!wins[i]->tile)
					repaint(w_outer(wins[i]));
			}
		}
	strcpy(dicons[2].name, ren.buf);
	repaint(dicon_rect(2));
}

static void ren_keys(const char *s, int n)
{
	int i, used, x0, x1;

	for (i = 0; i < n; i += used ? used : 1) {
		unsigned char c = s[i];

		used = 1;
		if (c == 033 && n == 1) {	/* Escape (alone): as it was */
			ren_end(0);
			return;
		}
		if (c == '\r' || c == '\n') {
			ren_end(1);
			return;
		}
		if (c >= 32 && c < 127 && (c == '/' || c == ':' ||	/* (not in a name; nor wider) */
		    (!nf_sel(&ren.f, &x0, &x1) && text_w(ren.buf, ren.f.len) >= REN_W - 16)))
			continue;
		nf_key(&ren.f, s + i, n - i, &used);
	}
	ren_redraw();
}

/* a press in the box: the caret, a word, all of it; then dragged */
static void ren_down(int x, int y)
{
	tbox_down(&ren.f, ren_x(), x, y);
	ren.drag = 1;
	ren_redraw();
}

static void ren_moved(int x)
{
	if (ren.drag && nf_drag(&ren.f, tbox_index(&ren.f, x - ren_x())))
		ren_redraw();
}
#endif

#ifdef MACPLUS
/* ---- NuggetInstall: Nugget Linux onto blank floppies ---- */

/*
 * As the Plus desktop's NuggetInstall (desktop/nuginstall.c): it looks at
 * what's in each drive and says what to put where; with two drives a disk
 * is copied from one to the other, with one a part at a time, the disks
 * swapped (each swap checked: the disk copied is known by its first 4 KB,
 * and told from the new copy by its last 4 KB, which is written last).
 *
 * The floppy work is a helper's, fdcopy -s (fdcopy.c): looking at a disk,
 * the sums, and the copy, through its buffers, a dot a piece back to us.
 * We only ask the drives if there's a disk in (an ioctl: no waiting), so
 * the desktop goes on while it works. Cancel (or closing it) kills the
 * helper, which gives its memory back.
 *
 * Disks: disk 1 has the loader's header at 0xA00 (floppy/layout.h), disk 2
 * its own there.
 */
#define MACFD_STATUS	_IOR(2, 0x60, int)	/* bit 0: a disk in, bit 1: locked */
#define NI_W	420
#define NI_H	296
#define NBW	104
#define NBH	22
#define NBY	(NI_H - 36)
#define NDY	166			/* the drives' pictures */
#define NDW	172
#define NDH	42
#define NPY	(NDY + NDH + 22)	/* the progress bar */
#define NCH	200			/* a disk: 800 KB in 4 KB pieces */
#define MINBUF	8			/* the least to copy with, one drive */
#define MINBUF2	3			/* ...two drives */
#define RESERVE	8
#define FACT_SECS 15

enum { D_EMPTY, D_D1, D_D2, D_BLANK, D_MAC, D_OTHER, D_COPY };
enum { NS_WELCOME, NS_NEED_SRC, NS_NEED_DST, NS_CONFIRM, NS_COPY, NS_AGAIN_SRC,
       NS_AGAIN_DST, NS_DONE, NS_FAILED, NS_NODRIVE, NS_LOOK };

static const char *const facts[] = {
	"The chicken nugget was developed in the 1950s by Robert C. Baker.",
	"Most nuggets are made of chicken, but this one is made of Linux.",
	"Chicken nuggets were originally called \"Chicken Crispies\".",
	"Perdue Farms trademarked dinosaur-shaped nuggets in 1991.",
	"Chicken nuggets typically contain 40 to 50 calories per piece.",
	"Chicken nuggets were first developed in a Cornell University lab in 1963.",
	"McDonald's released their popular nuggets in the US in 1983.",
};
#define NFACTS	(int)(sizeof(facts) / sizeof(facts[0]))

struct ni {
	struct drv {
		int dev, fd, kind, locked, has2, erase_ok, same;
		char id[9], name[28];
	} dr[2];
	int ndrv, st, held, blink, step, ndisks, want, src, dst;
	char setid[9];
	int parts, part, pa, pb, writing, done_ops;
	long srcsum, dstsum;
	int fact;
	long long fact_at, poll_at;
	char head[64], body[480], note[120];
	const char *blab[3];
	int cy;				/* the welcome's choice: its y */
	/* the helper: its pid, its pipes, the answer it's working on */
	pid_t hpid;
	int hin, hout, rn;
	char rbuf[96];
	void (*k)(const char *ans);
	int look;			/* the drive being looked at (i) */
};

static struct win *ni_win;
static struct ni *N;


static const char *dname(int i)
{
	return N->dr[i].dev ? "external drive" : "internal drive";
}

static const char *what(int k)
{
	if ((N->ndisks ? N->ndisks : N->want) == 1)
		return "the Nugget Linux Single Disk";
	return k == 1 ? "Nugget Linux Disk 1" : "Nugget Linux Disk 2";
}

static const char *contents(int i)
{
	static char s[34];
	struct drv *d = &N->dr[i];

	switch (d->kind) {
	case D_EMPTY:
		return "empty";
	case D_D1:
		return d->has2 ? "Nugget Linux Disk 1" : "Nugget Linux Single Disk";
	case D_D2:
		return "Nugget Linux Disk 2";
	case D_COPY:
		if ((N->ndisks ? N->ndisks : N->want) == 1)
			return "Nugget Linux Single Disk";
		return N->step == 1 ? "Nugget Linux Disk 1" : "Nugget Linux Disk 2";
	case D_MAC:
		SET(s, "\"", d->name, "\"");
		return s;
	case D_BLANK:
		return d->locked ? "Locked disk" : "Blank disk";
	}
	return d->locked ? "Locked disk" : "A disk";
}

static int wants_disk(int i)
{
	if (N->dr[i].kind != D_EMPTY)
		return 0;
	switch (N->st) {
	case NS_NEED_SRC:
	case NS_AGAIN_SRC:
	case NS_AGAIN_DST:
		return 1;
	case NS_NEED_DST:
		return N->ndrv == 1 || i == N->dst;
	}
	return 0;
}

static int box_x(int i)
{
	return N->ndrv == 1 ? (NI_W - NDW) / 2 : i == 0 ? NI_W / 2 - NDW - 22 : NI_W / 2 + 22;
}

static int nbx(int i)
{
	return NI_W - 20 - NBW - (i == 1 ? 0 : i == 0 ? NBW + 14 : 2 * (NBW + 14));
}

/* s, broken into lines at spaces to fit w ('\n' a new line): the y after */
static int wrap(int x, int y, int w, const char *s, int draw)
{
	while (*s) {
		int n = 0, fit = 0;

		while (s[n] && s[n] != '\n') {
			while (s[n] && s[n] != ' ' && s[n] != '\n')
				n++;
			if (text_w(s, n) > w && fit)
				break;
			fit = n;
			if (s[n] == ' ')
				n++;
		}
		if (!fit || s[fit] == '\n' || !s[fit])
			fit = n;
		if (draw)
			text_n(x, y, s, fit, BLACK);
		y += font_h + 1;
		s += fit;
		while (*s == ' ')
			s++;
		if (*s == '\n') {
			s++;
			y += 4;
		}
	}
	return y;
}

/* a circle of radius r at cx, cy: its outline, or filled */
static void circle(int cx, int cy, int r, int filled)
{
	int x, y;

	for (y = -r; y <= r; y++)
		for (x = -r; x <= r; x++) {
			int d = x * x + y * y;

			if (filled ? d <= r * r + 1 : d <= r * r + r && d > r * r - r)
				fill(cx + x, cy + y, cx + x + 1, cy + y + 1, BLACK);
		}
}

static const char *const choice[2] = { "Two-disk set (desktop)", "Single disk (shell only)" };

static int choice_x(int c)
{
	return c ? 16 + 16 + str_w(choice[0]) + 28 : 16;
}

static int prog_on(void)
{
	return N->st == NS_COPY || N->st == NS_AGAIN_SRC || N->st == NS_AGAIN_DST ||
	       ((N->st == NS_NEED_DST || N->st == NS_CONFIRM) && N->ndrv == 1 && N->done_ops);
}

/* the welcome's text, when it's long, where the drives go */
static int ni_wfull(void)
{
	int y;

	if (N->st != NS_WELCOME)
		return 0;
	y = wrap(16, 22 + font_h, NI_W - 32, N->body, 0);
	if (N->note[0])
		y = wrap(16, y + 4, NI_W - 32, N->note, 0);
	return y + 6 + font_h + 2 > NDY - 18;
}

static void ni_draw(struct win *w, struct rect r)
{
	int ox = w->x, oy = w->y, y, i, c, full = ni_wfull();

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	/* the heading (bold: twice), a line, what to do, a note */
	text(ox + 16, oy + 12, N->head, BLACK);
	text(ox + 17, oy + 12, N->head, BLACK);
	fill(ox + 16, oy + 14 + font_h, ox + NI_W - 15, oy + 15 + font_h, BLACK);
	y = wrap(ox + 16, oy + 22 + font_h, NI_W - 32, N->body, 1);
	if (N->note[0])
		y = wrap(ox + 16, y + 4, NI_W - 32, N->note, 1);
	if (N->st == NS_WELCOME) {
		N->cy = y + 6 - oy;
		for (c = 0; c < 2; c++) {
			int x = ox + choice_x(c);

			circle(x + 5, y + 6 + 6, 5, 0);
			if ((c ? 1 : 2) == N->want)
				circle(x + 5, y + 6 + 6, 2, 1);
			text(x + 16, y + 6, choice[c], BLACK);
		}
		y += 6 + font_h + 2;
	}
	/* a Nugget Fact, if there's room above the drives */
	if (N->fact >= 0 && !full) {
		int bh = 3 * (font_h + 1), fy = oy + NDY - 30 - bh;

		if (fy < y + 8)
			fy = y + 8;
		if (fy + bh <= oy + NDY - 18) {
			text(ox + 16, fy, "Nugget Fact:", BLACK);
			text(ox + 17, fy, "Nugget Fact:", BLACK);
			wrap(ox + 16, fy + font_h + 1, NI_W - 32, facts[N->fact], 1);
		}
	}
	/* the drives: a box, its slot (a disk's edge in it), what's in it */
	for (i = 0; i < N->ndrv && !full; i++) {
		int x = ox + box_x(i), dy = oy + NDY, cx = x + NDW / 2, j;
		const char *cs = contents(i), *lab = N->dr[i].dev ? "External drive" : "Internal drive";

		rect(x, dy, NDW, NDH, BLACK);
		if (wants_disk(i)) {
			rect(x - 1, dy - 1, NDW + 2, NDH + 2, BLACK);
			rect(x - 2, dy - 2, NDW + 4, NDH + 4, BLACK);
			if (!N->blink) {	/* an arrow at it, blinking */
				fill(cx - 2, dy - 16, cx + 3, dy - 11, BLACK);
				for (j = 0; j < 7; j++)
					fill(cx - 7 + j, dy - 11 + j, cx + 8 - j, dy - 10 + j, BLACK);
			}
		}
		fill(cx - 40, dy + 9, cx + 41, dy + 14, BLACK);
		if (N->dr[i].kind != D_EMPTY)
			fill(cx - 36, dy + 10, cx + 37, dy + 13, WHITE);
		text(cx - str_w(cs) / 2, dy + 20, cs, BLACK);
		text(cx - str_w(lab) / 2, dy + NDH + 3, lab, BLACK);
	}
	/* from the drive copied to the one copied onto */
	if (N->ndrv == 2 && !full && N->st == NS_COPY) {
		int x0 = ox + box_x(0) + NDW + 4, x1 = ox + box_x(1) - 4, fy = oy + NDY + NDH / 2, j;

		fill(x0 + 2, fy - 1, x1 - 1, fy + 1, BLACK);
		for (j = 0; j < 6; j++)
			if (N->src == 0)
				fill(x1 - 2 - j, fy - j, x1 - 1 - j, fy + j, BLACK);
			else
				fill(x0 + 2 + j, fy - j, x0 + 3 + j, fy + j, BLACK);
	}
	if (prog_on()) {
		int pw = NI_W - 48;

		rect(ox + 24, oy + NPY, pw, 12, BLACK);
		fill(ox + 26, oy + NPY + 2, ox + 26 + (pw - 4) * N->done_ops / (2 * NCH), oy + NPY + 10, BLACK);
	}
	/* the buttons: [1] the default (heavier), [0] left of it, [2] left of that */
	for (i = 0; i < 3; i++) {
		int x = ox + nbx(i), by = oy + NBY;

		if (!N->blab[i])
			continue;
		fill(x, by, x + NBW, by + NBH, i == N->held ? BLACK : WHITE);
		rect(x, by, NBW, NBH, BLACK);
		if (i == 1) {
			rect(x - 2, by - 2, NBW + 4, NBH + 4, BLACK);
			rect(x - 3, by - 3, NBW + 6, NBH + 6, BLACK);
		}
		text(x + (NBW - str_w(N->blab[i])) / 2, by + (NBH - font_h) / 2, N->blab[i],
		     i == N->held ? WHITE : BLACK);
	}
}

/*
 * What was last drawn, a sum of each part: only what's changed is drawn
 * again (all of it, each time, made the window flash).
 */
static unsigned long sum_str(unsigned long h, const char *t)
{
	while (t && *t)
		h = (h ^ (u8)*t++) * 16777619UL;
	return h * 31 + 7;
}

static unsigned long ni_sum[8];		/* text, drives 2, flow, progress, buttons 3 */
static int ni_full_was = -1;

static void ni_part(int k, unsigned long v, struct rect r)
{
	if (ni_sum[k] == v)
		return;
	ni_sum[k] = v;
	repaint(r_and(R(ni_win->x + r.x0, ni_win->y + r.y0, ni_win->x + r.x1, ni_win->y + r.y1),
		      w_content(ni_win)));
}

static void ni_show(void)
{
	int i, full;

	if (quiet() || ni_win->tile)
		return;
	full = ni_wfull();
	if (full != ni_full_was) {		/* (the drives in, or out): all */
		ni_full_was = full;
		memset(ni_sum, 0, sizeof(ni_sum));
		repaint(w_content(ni_win));
	}
	ni_part(0, sum_str(sum_str(sum_str(2166136261UL, N->head), N->body), N->note) * 31 +
		(N->st == NS_WELCOME ? N->want : 0) * 7 + N->fact + 1,
		R(0, 0, NI_W, full ? NBY - 8 : NDY - 18));
	for (i = 0; i < N->ndrv && !full; i++)
		ni_part(1 + i, sum_str(N->dr[i].kind * 3 + wants_disk(i) + 1, contents(i)),
			R(box_x(i) - 8, NDY - 18, box_x(i) + NDW + 8, NDY + NDH + 5 + font_h));
	if (N->ndrv == 2 && !full)
		ni_part(3, (N->st == NS_COPY) * 5 + N->src + 1,
			R(box_x(0) + NDW + 8, NDY, box_x(1) - 8, NDY + NDH));
	ni_part(4, prog_on() * 1000 + N->done_ops + 1, R(24, NPY, NI_W - 24, NPY + 12));
	for (i = 0; i < 3; i++)
		ni_part(5 + i, sum_str(i == N->held ? 2 : 1, N->blab[i]),
			R(nbx(i) - 3, NBY - 3, nbx(i) + NBW + 3, NBY + NBH + 3));
}

static void ni_show(void);

static void ni_show_progress(void)
{
	ni_show();
}

static void buttons(const char *left, const char *right)
{
	N->blab[0] = left;
	N->blab[1] = right;
	N->blab[2] = NULL;
	N->held = -1;
}

static int free_pages(void)
{
	char *p = strstr(slurp("/proc/meminfo"), "MemFree:");

	if (!p)
		return 0;
	p += 8;
	return pnum(&p) / 4;
}

/* --- the helper --- */

static void helper(const char *cmd, void (*k)(const char *ans))
{
	N->k = k;
	N->rn = 0;
	write(N->hin, cmd, strlen(cmd));
	write(N->hin, "\n", 1);
}

/* a command: its letter, a drive, numbers */
static void hcmd(char c, int d, int a, int b, int l, int nargs, void (*k)(const char *))
{
	char s[40], *p = s;

	*p++ = c;
	*p++ = ' ';
	p = put_num(p, d, 0);
	if (nargs > 0)
		*p++ = ' ', p = put_num(p, a, 0);
	if (nargs > 1)
		*p++ = ' ', p = put_num(p, b, 0);
	if (nargs > 2)
		*p++ = ' ', p = put_num(p, l, 0);
	helper(s, k);
}

static long ans_num(const char *a)
{
	long v = 0;
	int neg = 0;

	a += 2;
	if (*a == '-')
		neg = 1, a++;
	while (*a >= '0' && *a <= '9')
		v = v * 10 + *a++ - '0';
	return neg ? -v : v;
}

/* what the helper's said: dots (a piece each), and an answer line */
static void ni_helper_read(void)
{
	char b[64];
	int n = read(N->hout, b, sizeof(b)), i;

	if (n <= 0) {			/* gone (killed?): nothing more from it */
		fd_unwatch(N->hout);
		close(N->hout);
		N->hout = -1;
		return;
	}
	for (i = 0; i < n; i++) {
		if (b[i] == '.' && N->rn == 0) {
			N->done_ops++;
			if (N->done_ops % 4 == 0)
				ni_show_progress();
			continue;
		}
		if (b[i] != '\n') {
			if (N->rn < (int)sizeof(N->rbuf) - 1)
				N->rbuf[N->rn++] = b[i];
			continue;
		}
		N->rbuf[N->rn] = 0;
		N->rn = 0;
		if (N->k) {
			void (*k)(const char *) = N->k;

			N->k = NULL;
			k(N->rbuf);
		}
	}
}

/* --- the drives --- */

static int disk_in(int i)
{
	int s = 0;

	if (ioctl(N->dr[i].fd, MACFD_STATUS, &s) < 0)
		return 0;
	N->dr[i].locked = (s & 2) != 0;
	return s & 1;
}

static void ni_eject(int i)
{
	ioctl(N->dr[i].fd, FDEJECT, 0);
	N->dr[i].kind = D_EMPTY;
	N->dr[i].erase_ok = 0;
}

static int nempty(void)
{
	int i, n = 0;

	for (i = 0; i < N->ndrv; i++)
		n += N->dr[i].kind == D_EMPTY;
	return n;
}

static int ours(int i)
{
	return (N->dr[i].kind == D_D1 || N->dr[i].kind == D_D2) && N->ndisks &&
	       !strcmp(N->dr[i].id, N->setid);
}

static int is_src(int i)
{
	if (N->step == 1)
		return N->dr[i].kind == D_D1 && (N->dr[i].has2 ? 2 : 1) == N->want;
	return N->dr[i].kind == D_D2 && ours(i);
}

static int could_target(int i)
{
	switch (N->dr[i].kind) {
	case D_BLANK:
	case D_MAC:
	case D_OTHER:
		return 1;
	case D_D1:
	case D_D2:
		return N->ndisks && !ours(i);
	}
	return 0;
}

static const char *where(void)
{
	static char s[32];
	int i;

	if (N->ndrv == 1)
		return "the drive";
	if (nempty() == 2)
		return "either drive";
	for (i = 0; i < N->ndrv; i++)
		if (N->dr[i].kind == D_EMPTY)
			break;
	SET(s, "the ", dname(i < N->ndrv ? i : 0));
	return s;
}

/* why drive i's disk isn't wanted where it is, into note; then it's ejected */
static void out(int i, int as_src)
{
	struct drv *d = &N->dr[i];

	if (d->kind == D_COPY)
		SET(N->note, "The new disk is out: label it \"", what(N->step), "\".");
	else if (as_src && d->kind == D_D1 && N->step == 1 && (d->has2 ? 2 : 1) != N->want)
		SET(N->note, d->has2 ? "That's Nugget Linux Disk 1 of the two-disk set, but the "
		    "single disk was chosen." : "That's the single disk, but the two-disk set was chosen.");
	else if (d->kind == D_D2 && N->step == 1)
		SET(N->note, "Nugget Linux Disk 2 is out for now: it's copied after Disk 1.");
	else if (d->kind == D_D1 && N->step == 2 && ours(i))
		SET(N->note, "That's Nugget Linux Disk 1, which is done. Disk 2 is next.");
	else if (!as_src && ours(i))
		SET(N->note, "That's Nugget Linux Disk ", d->kind == D_D1 ? "1" : "2",
		    " of this set: it can't be written on.");
	else if (!as_src && d->locked)
		SET(N->note, "That disk is locked. Slide its tab to unlock it, or use another disk.");
	else if (d->kind == D_D1 || d->kind == D_D2)
		SET(N->note, "That disk is from a different Nugget Linux.");
	else if (as_src && N->ndrv == 2)
		SET(N->note, "The disk in the ", dname(i), " is out, to make room.");
	else
		SET(N->note, "That isn't ", what(N->step), ".");
	ni_eject(i);
}

static void fail(const char *h, const char *b);
static void welcome(void);
static void start_copy(void);
static void begin_read(void);
static void begin_write(void);

/* drive t as the one to write on: 0 it's ready, else waiting */
static int target_ok(int t)
{
	struct drv *d = &N->dr[t];

	if (d->kind == D_EMPTY || (N->ndrv == 1 && is_src(t)) || !could_target(t) || d->locked) {
		if (d->kind != D_EMPTY) {
			if (N->ndrv == 1 && is_src(t)) {
				SET(N->note, "That's the disk being copied. Put in a blank disk now.");
				ni_eject(t);
			} else
				out(t, 0);
		}
		N->st = NS_NEED_DST;
		N->dst = t;
		SET(N->head, "Insert a blank disk");
		SET(N->body, "Put a blank 800K disk in the ", N->ndrv == 1 ? "drive" : dname(t), ": ",
		    what(N->step), " goes onto it. Everything on it will be erased.");
		buttons(NULL, "Cancel");
		return 1;
	}
	if (d->kind != D_BLANK && !d->erase_ok) {
		N->st = NS_CONFIRM;
		N->dst = t;
		SET(N->head, "Erase this disk?");
		if (d->kind == D_MAC)
			SET(N->body, "The disk in the ", dname(t), " is the Mac disk \"", d->name,
			    "\". Everything on it will be erased, to put ", what(N->step), " on it.");
		else if (d->kind == D_OTHER)
			SET(N->body, "The disk in the ", dname(t), " has something on it. It will be "
			    "erased, to put ", what(N->step), " on it.");
		else
			SET(N->body, "The disk in the ", dname(t), " has a different Nugget Linux on "
			    "it. It will be erased, to put ", what(N->step), " on it.");
		buttons("Eject", "Install");
		return 1;
	}
	N->dst = t;
	return 0;
}

/* what's next, from what's in the drives */
static void plan(void)
{
	int i, s = -1;

	for (i = 0; i < N->ndrv; i++)
		if (is_src(i))
			s = i;
	if (s < 0) {
		if (!nempty()) {
			int e = N->ndrv - 1;

			for (i = N->ndrv - 1; i >= 0; i--)
				if (!could_target(i))
					e = i;
			out(e, 1);
		} else if (N->ndrv == 2)
			for (i = 0; i < N->ndrv; i++)
				if (N->dr[i].kind != D_EMPTY && !could_target(i))
					out(i, 1);
		N->st = NS_NEED_SRC;
		SET(N->head, "Insert ", what(N->step));
		if (N->step == 1 && N->want == 1)
			SET(N->body, "Put the single Nugget Linux disk (the shell, on one disk) in ",
			    where(), ".");
		else if (N->step == 1)
			SET(N->body, "Put ", what(1), " in ", where(), ". It's the disk that starts "
			    "Nugget Linux.");
		else
			SET(N->body, "Put Nugget Linux Disk 2 in ", where(), ".");
		buttons(NULL, "Cancel");
		return;
	}
	N->src = s;
	if (N->step == 1) {
		strcpy(N->setid, N->dr[s].id);
		N->ndisks = N->dr[s].has2 ? 2 : 1;
		SET(N->head, "Insert ", what(N->step));
	}
	if (N->ndrv == 1 || !target_ok(1 - s))
		start_copy();
}

/* --- the copy --- */

static void copy_text(void)
{
	char pt[32] = "", a[8], b[8];

	if (N->parts > 1) {
		put_num(a, N->part, 0);
		put_num(b, N->parts, 0);
		SET(pt, " (part ", a, " of ", b, ")");
	}
	SET(N->head, "Copying ", what(N->step));
	if (N->writing)
		SET(N->body, "Writing the new disk", pt, "...");
	else
		SET(N->body, "Reading ", what(N->step), pt, "...");
	if (N->ndrv == 1)
		ADD(N->body, "\nLeave the disk in till NuggetInstall asks for the other one.");
	buttons(NULL, "Cancel");
}

static void read_done(const char *a);
static void write_done(const char *a);

static void begin_read(void)
{
	N->pa = NCH * (N->part - 1) / N->parts;
	N->pb = NCH * N->part / N->parts;
	N->writing = 0;
	N->st = NS_COPY;
	copy_text();
	ni_show();
	hcmd('r', N->dr[N->src].dev, N->pa, N->pb, 0, 2, read_done);
}

static void begin_write(void)
{
	N->writing = 1;
	N->dr[N->dst].kind = D_COPY;
	N->st = NS_COPY;
	copy_text();
	ni_show();
	hcmd('w', N->dr[N->dst].dev, N->pa, N->pb, N->part == N->parts, 3, write_done);
}

static void got_srcsum(const char *a)
{
	N->srcsum = ans_num(a);
	N->note[0] = 0;
	begin_read();
}

static void got_bufs(const char *a)
{
	long n = ans_num(a);

	if (!n) {
		fail("Not enough memory", "There isn't enough free memory to copy the disk. "
		     "Close some programs and try again, or close the desktop and copy from the "
		     "text screen (the desktop starts again afterwards).");
		N->blab[2] = "Quit";
		N->blab[0] = "Close Desktop";
		ni_show();
		return;
	}
	N->parts = (NCH + n - 1) / n;
	N->part = 1;
	N->done_ops = 0;
	if (N->ndrv == 1 && N->parts > 1) {
		SET(N->note, "Looking at the end of the disk...");
		ni_show();
		hcmd('s', N->dr[N->src].dev, NCH - 1, 0, 0, 1, got_srcsum);
		return;
	}
	begin_read();
}

static void got_first(const char *a)
{
	if (ans_num(a) < 0) {
		fail("The disk can't be read", NULL);
		return;
	}
	hcmd('a', N->ndrv == 2 ? MINBUF2 : MINBUF, 0, 0, 0, 0, got_bufs);
}

static void start_copy(void)
{
	N->note[0] = 0;
	N->writing = 0;
	N->st = NS_LOOK;
	SET(N->head, "Copying ", what(N->step));
	SET(N->body, "Getting ready...");
	buttons(NULL, "Cancel");
	ni_show();
	hcmd('f', N->dr[N->src].dev, 0, 0, 0, 0, got_first);
}

static void disk_done(void)
{
	if (N->ndrv == 2)
		ni_eject(N->src);
	ni_eject(N->dst);
	if (N->step < N->ndisks) {
		N->step++;
		plan();
		SET(N->note, "Disk 1 is done: label the new disk \"Nugget Linux Disk 1\".");
		if (N->st == NS_NEED_SRC && N->ndrv == 2 && nempty() == 2)
			SET(N->body, "Put Nugget Linux Disk 2 in either drive, and another blank "
			    "disk in the other.");
		return;
	}
	N->st = NS_DONE;
	SET(N->head, "Nugget Linux is installed");
	if (N->ndisks == 2)
		SET(N->body, "The new set is ready. Label the disks \"Nugget Linux Disk 1\" and "
		    "\"Nugget Linux Disk 2\". To start it, put Disk 1 in the internal drive and "
		    "turn the Mac on; it asks for Disk 2.");
	else
		SET(N->body, "The new disk is ready: label it \"Nugget Linux\". To start it, put "
		    "it in the internal drive and turn the Mac on.");
	N->note[0] = 0;
	buttons("Quit", "Make Another");
}

static void read_done(const char *a)
{
	if (ans_num(a) < 0) {
		fail("The disk can't be read", NULL);
		return;
	}
	if (N->ndrv == 2) {
		begin_write();
		return;
	}
	ni_eject(N->src);
	if (N->part == 1) {
		target_ok(0);
		SET(N->head, "Now insert a blank disk");
	} else {
		N->st = NS_AGAIN_DST;
		SET(N->head, "Insert the new disk again");
		SET(N->body, "Put the disk you're installing on (the new disk) back in the drive.");
		buttons(NULL, "Cancel");
	}
	ni_show();
}

static void write_done(const char *a)
{
	if (ans_num(a) < 0) {
		fail("The new disk can't be written", NULL);
		return;
	}
	if (N->part < N->parts) {
		N->part++;
		if (N->ndrv == 2) {
			begin_read();
			return;
		}
		ni_eject(N->dst);
		N->st = NS_AGAIN_SRC;
		SET(N->head, "Insert ", what(N->step), " again");
		SET(N->body, "Put ", what(N->step), " (the disk being copied) back in the drive.");
		buttons(NULL, "Cancel");
		ni_show();
		return;
	}
	N->dr[N->dst].kind = D_COPY;
	disk_done();
	ni_show();
}

static void got_dstsum(const char *a)
{
	N->dstsum = ans_num(a);
	N->note[0] = 0;
	begin_write();
}

/* the target, accepted: with one drive, its last piece first (to know it
 * from the disk copied when it comes back) */
static void target_ready(void)
{
	if (N->ndrv == 1) {
		if (N->parts > 1) {
			SET(N->note, "Looking at the new disk...");
			ni_show();
			hcmd('s', N->dr[N->dst].dev, NCH - 1, 0, 0, 1, got_dstsum);
			return;
		}
		begin_write();
	} else
		start_copy();
}

static void fail(const char *h, const char *b)
{
	N->st = NS_FAILED;
	SET(N->head, h);
	if (b)
		SET(N->body, b);
	else if (N->writing)
		SET(N->body, "Writing the new disk failed. If it's locked, unlock it (slide its "
		    "tab); otherwise try another disk.");
	else
		SET(N->body, what(N->step), " couldn't be read: it may be damaged, or dirty. "
		    "Try again, or copy it from another set.");
	N->note[0] = 0;
	N->done_ops = 0;
	buttons("Quit", "Try Again");
	ni_show();
}

/* --- disks coming in --- */

/* a disk put back (one drive, a swap): is it the one wanted? */
static void again_checked(int i, int same)
{
	if (same && N->st == NS_AGAIN_DST && N->dr[i].locked) {
		SET(N->note, "That disk is locked now. Unlock it (slide its tab), and put it in again.");
		same = 0;
	}
	if (!same) {
		ni_eject(i);
		ni_show();
		return;
	}
	N->note[0] = 0;
	if (N->st == NS_AGAIN_SRC)
		begin_read();
	else
		begin_write();
}

static void got_againsum(const char *a)
{
	long s = ans_num(a);
	int i = N->look;

	if (N->st == NS_AGAIN_SRC && s != N->srcsum) {
		SET(N->note, "That's the new disk. Put in ", what(N->step), ", the disk being copied.");
		again_checked(i, 0);
	} else if (N->st == NS_AGAIN_DST && s == N->srcsum) {
		SET(N->note, "That's ", what(N->step), ", the disk being copied. Put in the new disk.");
		again_checked(i, 0);
	} else
		again_checked(i, 1);
}

static void inserted(int i)
{
	switch (N->st) {
	case NS_NEED_SRC:
	case NS_NEED_DST:
		if (N->st == NS_NEED_DST && N->ndrv == 1) {
			if (!target_ok(i))
				target_ready();
			break;
		}
		N->note[0] = 0;
		plan();
		break;
	case NS_AGAIN_SRC:
	case NS_AGAIN_DST:
		/* the disk copied and the new one start the same; the new one's
		 * end isn't copied yet */
		if (N->dr[i].kind != D_EMPTY && N->dr[i].same && N->srcsum != N->dstsum) {
			N->look = i;
			hcmd('s', N->dr[i].dev, NCH - 1, 0, 0, 1, got_againsum);
			return;
		}
		if (!N->dr[i].same)
			SET(N->note, N->st == NS_AGAIN_SRC ? "That isn't " : "That isn't the disk "
			    "you're installing on.", N->st == NS_AGAIN_SRC ? what(N->step) : "",
			    N->st == NS_AGAIN_SRC ? "." : "");
		again_checked(i, N->dr[i].same);
		return;
	}
	ni_show();
}

/* the helper's look at a disk: "i K HAS2 ID SAME NAME" */
static void identified(const char *a)
{
	int i = N->look;
	struct drv *d = &N->dr[i];
	int st = N->st;

	d->kind = a[2] == '1' ? D_D1 : a[2] == '2' ? D_D2 : a[2] == 'm' ? D_MAC :
		  a[2] == 'x' ? D_OTHER : D_BLANK;
	d->erase_ok = 0;
	d->has2 = a[4] == '1';
	memcpy(d->id, a + 6, 8);
	d->id[8] = 0;
	d->same = a[15] == '1';
	strncpy(d->name, a + 17, sizeof(d->name) - 1);
	N->note[0] = 0;
	if (st == NS_WELCOME || st == NS_DONE || st == NS_FAILED || st == NS_CONFIRM) {
		if (st == NS_WELCOME && d->kind == D_D1) {
			N->want = d->has2 ? 2 : 1;
			welcome();
		}
		ni_show();
	} else
		inserted(i);
}

static void identify(int i)
{
	N->look = i;
	SET(N->note, "Looking at the disk in the ", dname(i), "...");
	ni_show();
	hcmd('i', N->dr[i].dev, 0, 0, 0, 0, identified);
}

/* now and then while waiting: disks in or out */
static void poll_drives(void)
{
	int i;

	if (N->k || N->hout < 0 || N->st == NS_NODRIVE)
		return;
	for (i = 0; i < N->ndrv; i++) {
		int in = disk_in(i);

		if (in && N->dr[i].kind == D_EMPTY) {
			identify(i);
			return;
		}
		if (!in && N->dr[i].kind != D_EMPTY) {
			N->dr[i].kind = D_EMPTY;
			N->dr[i].erase_ok = 0;
			if ((N->st == NS_NEED_SRC || N->st == NS_NEED_DST || N->st == NS_CONFIRM) &&
			    !(N->ndrv == 1 && N->done_ops))
				plan();
			ni_show();
		}
	}
}

static void welcome(void)
{
	int n = free_pages() - RESERVE, p;
	char k[8];

	N->st = NS_WELCOME;
	N->ndisks = 0;
	SET(N->head, "Welcome to NuggetInstall");
	SET(N->body, "NuggetInstall copies Nugget Linux onto blank 800K floppies (everything on "
	    "them is erased). You can do a single disk shell-only install, or a dual-disk "
	    "desktop set install.\n");
	if (N->ndrv == 2)
		ADD(N->body, "Each disk is copied from one drive to the other.");
	else {
		p = n >= MINBUF ? (NCH + n - 1) / n : 0;
		put_num(k, 2 * p - 1, 0);
		if (p == 1)
			ADD(N->body, "With one drive, you'll swap each disk for its new copy once.");
		else if (p && p <= 3)
			ADD(N->body, "With one drive, you'll swap disks about ", k, " times for each disk.");
		else {
			if (p)
				ADD(N->body, "With one drive and the desktop open, that's about ", k,
				    " swaps a disk. ");
			else
				ADD(N->body, "With one drive and the desktop open, there isn't memory "
				    "to copy through. ");
			ADD(N->body, "Close Desktop copies from the text screen instead, with far fewer.");
			N->note[0] = 0;
			buttons(p ? "Copy Here" : NULL, "Close Desktop");
			N->blab[2] = "Quit";
			return;
		}
	}
	N->note[0] = 0;
	buttons("Quit", "Begin");
}

/* Close Desktop: the shell's installer, then the desktop again */
static const char *after_quit;

static void ni_button(int b)
{
	const char *l = N->blab[b];

	if (!l)
		return;
	if (!strcmp(l, "Quit") || !strcmp(l, "Cancel")) {
		win_close(ni_win);
		return;
	}
	if (!strcmp(l, "Close Desktop")) {
		after_quit = "echo; nuggetinstall; echo 'Starting the desktop again...'; exec desktop";
		quit = 1;
	} else if (!strcmp(l, "Begin") || !strcmp(l, "Copy Here")) {
		N->step = 1;
		N->ndisks = 0;
		plan();
	} else if (!strcmp(l, "Make Another")) {
		N->step = 1;
		welcome();
	} else if (!strcmp(l, "Try Again")) {
		N->note[0] = 0;
		if (N->ndrv == 1)
			ni_eject(0);
		else if (N->writing)
			ni_eject(N->dst);
		plan();
	} else if (!strcmp(l, "Install")) {
		N->dr[N->dst].erase_ok = 1;
		if (N->ndrv == 1 && N->done_ops)
			target_ready();
		else
			plan();
	} else if (!strcmp(l, "Eject")) {
		ni_eject(N->dst);
		if (N->ndrv == 1 && N->done_ops)
			target_ok(N->dst);
		else
			plan();
	}
	ni_show();
}

static int ni_on_button(int x, int y)
{
	int i;

	for (i = 0; i < 3; i++)
		if (N->blab[i] && x >= nbx(i) && x < nbx(i) + NBW && y >= NBY && y < NBY + NBH)
			return i;
	return -1;
}

static void ni_click(struct win *w, int x, int y, int dbl)
{
	int c;

	if (N->st == NS_WELCOME && y >= N->cy - 2 && y <= N->cy + font_h + 2)
		for (c = 0; c < 2; c++)
			if (x >= choice_x(c) && x < choice_x(c) + 16 + str_w(choice[c])) {
				N->want = c ? 1 : 2;
				welcome();
				ni_show();
				return;
			}
	N->held = ni_on_button(x, y);
	if (N->held >= 0)
		ni_show();
}

static void ni_up(struct win *w, int x, int y)
{
	int b = N->held;

	if (b < 0)
		return;
	N->held = -1;
	ni_show();
	if (ni_on_button(x - w->x, y - w->y) == b)
		ni_button(b);
}

static void ni_key(struct win *w, const char *s, int n)
{
	if (n != 1)
		return;
	if (s[0] == '\r' || s[0] == '\n')
		ni_button(1);
	else if (s[0] == 033 || s[0] == 'Q' - '@' || s[0] == 'W' - '@')
		win_close(w);
}

static void ni_tick(struct win *w)
{
	long long t = now_ms();

	if (t - N->fact_at >= FACT_SECS * 1000) {
		int f;

		do
			f = rand() % NFACTS;
		while (f == N->fact);
		N->fact = f;
		N->fact_at = t;
		ni_show();
	}
	if (t - N->poll_at < 500)
		return;
	N->poll_at = t;
	N->blink = !N->blink;
	if (!quiet() && !w->tile) {
		int i;

		for (i = 0; i < N->ndrv; i++)
			if (wants_disk(i)) {
				int cx = w->x + box_x(i) + NDW / 2;

				repaint(R(cx - 8, w->y + NDY - 16, cx + 9, w->y + NDY - 4));
			}
	}
	poll_drives();
	ni_show();		/* (what changed while a menu was open, too) */
}

static void ni_close(struct win *w)
{
	int i;

	if (N->hpid > 0) {		/* (its buffers, its drives: given back) */
		kill(N->hpid, SIGKILL);
		waitpid(N->hpid, NULL, 0);
	}
	if (N->hin >= 0)
		close(N->hin);
	if (N->hout >= 0) {
		fd_unwatch(N->hout);
		close(N->hout);
	}
	for (i = 0; i < N->ndrv; i++)
		close(N->dr[i].fd);
	free(N);
	N = NULL;
	ni_win = NULL;
	release_drives();
}

static const struct win_ops ni_ops = { ni_draw, ni_key, ni_close, ni_click, ni_tick, NULL, ni_up,
	.app = "NuggetInstall" };

static void nuginstall(void)
{
	static char dev[] = "/dev/fd0";
	struct win *w;
	int i, pin[2], pout[2];

	if (ni_win) {
		if (ni_win->tile)
			restore_tile(ni_win);
		else
			win_raise(ni_win);
		return;
	}
	hold_drives();
	N = calloc(1, sizeof(*N));
	w = new_win(NI_W, NI_H, "NuggetInstall", &ni_ops);
	if (!N || !w) {
		free(N);
		free(w);
		N = NULL;
		release_drives();
		return;
	}
	N->hin = N->hout = -1;
	N->fact = -1;
	N->held = -1;
	N->want = 2;
	N->step = 1;
	srand(time(NULL) ^ getpid());
	for (i = 0; i < 2; i++) {
		dev[7] = '0' + i;
		if (access(dev, F_OK))
			continue;
		N->dr[N->ndrv].dev = i;
		N->dr[N->ndrv].fd = open(dev, O_RDONLY | O_NONBLOCK);
		if (N->dr[N->ndrv].fd >= 0)
			N->ndrv++;
	}
	/* the helper, on two pipes */
	if (N->ndrv && pipe(pin) == 0) {
		if (pipe(pout) == 0) {
			N->hpid = vfork();
			if (N->hpid == 0) {
				dup2(pin[0], 0);
				dup2(pout[1], 1);
				close(pin[0]);
				close(pin[1]);
				close(pout[0]);
				close(pout[1]);
				execl("/bin/fdcopy", "fdcopy", "-s", (char *)0);
				_exit(127);
			}
			close(pout[1]);
			N->hout = pout[0];
			fcntl(N->hout, F_SETFD, FD_CLOEXEC);
			fd_watch(N->hout, ni_helper_read);
		}
		close(pin[0]);
		N->hin = pin[1];
		fcntl(N->hin, F_SETFD, FD_CLOEXEC);
	}
	if (!N->ndrv || N->hout < 0) {
		N->st = NS_NODRIVE;
		SET(N->head, "No floppy drives");
		SET(N->body, "NuggetInstall found no floppy drive to use.");
		buttons(NULL, "Quit");
	} else
		welcome();
	w->data = N;
	ni_win = w;
	ni_full_was = -1;
	w->x = ((SW - NI_W - 2) / 2 + 1 + 4) & ~7;
	w->y = MBH + (SH - MBH - NI_H - 22) / 2 + TOP;
	win_add(w);
}

#endif

#ifdef FLOPPIES
/* ---- Floppy Saver: format a floppy as a Mac disk, bad sectors set aside ---- */

/*
 * As the Plus desktop's FloppySaver (nxfiles.c, saver_app): the drive,
 * the disk's name and size, then Format (after an alert). The work is the
 * floppysaver command's (hfs/floppysaver.c, libhfs: on the set, not the
 * single disk), run as a helper with -m: it says how far it's got, a line
 * at a time, and we draw the bar for the 80 tracks.
 */
#define SV_W	330
#define SV_H	218
#define SV_X	84
#define SV_DRIVE_Y 52
#define SV_NAME_Y 76
#define SV_SIZE_Y 108
#define SV_STAT_Y 134
#define SV_BAR_Y 154
#define SV_BTN_Y (SV_H - 34)
#define SV_FMT_X (SV_W - 16 - 84)
#define SV_QUIT_X (SV_FMT_X - 14 - 84)

struct saver {
	int drive, sides, have[2], track, held;
	char name[28], msg[120], how[80];
	struct nf nf;			/* (the name's editing: nugfield.h) */
	int ndrag;			/* a selection being dragged in it */
	pid_t pid;			/* the helper, while it formats */
	int fd, rn, quit_after;
	char rbuf[128];
};

static struct win *sv_win;
static struct saver *SV;

static const u16 ring_bits[12] = { 0x0F00, 0x30C0, 0x4020, 0x4020, 0x8010, 0x8010,
	0x8010, 0x8010, 0x4020, 0x4020, 0x30C0, 0x0F00 };
static const u16 dot_bits[12] = { 0, 0, 0, 0x0F00, 0x1F80, 0x1F80, 0x1F80, 0x1F80,
	0x0F00, 0, 0, 0 };

/* a radio button: a ring, a dot in it when on (grayed: no such drive) */
static void radio(int x, int y, int on, const char *label, int en)
{
	fill(x, y, x + 90, y + 14, WHITE);
	blit(x, y + 1, 12, 12, ring_bits, P_SET);
	if (on)
		blit(x, y + 1, 12, 12, dot_bits, P_SET);
	text(x + 18, y + (14 - font_h) / 2, label, BLACK);
	if (!en)
		fill(x, y, x + 90, y + 14, DIM);
}

static void sv_button(int x0, int y0, int x, const char *t, int def)
{
	int held = SV->held == x;

#ifdef COLOR8
	button8(x0 + x, y0 + SV_BTN_Y, 84, 20, t, def, held, 1);
	return;
#endif

	fill(x0 + x, y0 + SV_BTN_Y, x0 + x + 84, y0 + SV_BTN_Y + 20, held ? BLACK : WHITE);
	rect(x0 + x, y0 + SV_BTN_Y, 84, 20, BLACK);
	if (def) {
		rect(x0 + x - 2, y0 + SV_BTN_Y - 2, 88, 24, BLACK);
		rect(x0 + x - 3, y0 + SV_BTN_Y - 3, 90, 26, BLACK);
	}
	text(x0 + x + (84 - str_w(t)) / 2, y0 + SV_BTN_Y + (20 - font_h) / 2, t, held ? WHITE : BLACK);
}

static void sv_draw(struct win *w, struct rect r)
{
	int x0 = w->x, y0 = w->y, tw = str_w(SV->name), busy = SV->pid > 0, y, k, n;
	const char *m = SV->msg;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	text(x0 + 16, y0 + 10, "Formats a floppy, sets any bad sectors aside,", BLACK);
	text(x0 + 16, y0 + 10 + font_h + 2, "and makes it a Mac disk.", BLACK);
	text(x0 + 16, y0 + SV_DRIVE_Y + (14 - font_h) / 2, "Drive:", BLACK);
	text(x0 + 16, y0 + SV_NAME_Y + 3, "Name:", BLACK);
	text(x0 + 16, y0 + SV_SIZE_Y + (14 - font_h) / 2, "Size:", BLACK);
	radio(x0 + SV_X, y0 + SV_DRIVE_Y, SV->drive == 0, "Internal", SV->have[0]);
	radio(x0 + SV_X + 110, y0 + SV_DRIVE_Y, SV->drive == 1, "External", SV->have[1]);
	rect(x0 + SV_X, y0 + SV_NAME_Y, SV_W - SV_X - 16, 20, BLACK);
	(void)tw;
	tbox_draw(&SV->nf, x0 + SV_X + 4, y0 + SV_NAME_Y + 3, SV_W - SV_X - 24, !busy);
	radio(x0 + SV_X, y0 + SV_SIZE_Y, SV->sides == 2, "800K", 1);
	radio(x0 + SV_X + 110, y0 + SV_SIZE_Y, SV->sides == 1, "400K", 1);
	/* the message (two lines at most), then the bar or how it went */
	y = y0 + SV_STAT_Y;
	n = strlen(m);
	if (text_w(m, n) > SV_W - 32) {
		for (k = n; k > 0 && (m[k] != ' ' || text_w(m, k) > SV_W - 32); k--)
			;
		if (k > 0) {
			text_n(x0 + 16, y, m, k, BLACK);
			m += k + 1;
			y += font_h + 3;
		}
	}
	text(x0 + 16, y, m, BLACK);
	y += font_h + 3;
	if (SV->track >= 0) {
		rect(x0 + 16, y0 + SV_BAR_Y, SV_W - 32, 12, BLACK);
		fill(x0 + 18, y0 + SV_BAR_Y + 2, x0 + 18 + (SV_W - 36) * (SV->track + 1) / 80,
		     y0 + SV_BAR_Y + 10, BLACK);
	} else if (SV->how[0])
		text(x0 + 16, max(y, y0 + SV_BAR_Y), SV->how, BLACK);
	sv_button(x0, y0, SV_QUIT_X, "Quit", 0);
	sv_button(x0, y0, SV_FMT_X, "Format", 1);
}

/* the message and the bar only (each track: all of it was too slow) */
static void sv_status_area(void)
{
	if (quiet() || sv_win->tile)
		return;
	repaint(r_and(R(sv_win->x + 16, sv_win->y + SV_STAT_Y, sv_win->x + SV_W - 16,
			sv_win->y + SV_BTN_Y - 4), w_content(sv_win)));
}

static void sv_status(const char *m)
{
	strncpy(SV->msg, m, sizeof(SV->msg) - 1);
	SV->msg[sizeof(SV->msg) - 1] = 0;
	win_redraw(sv_win);
}

static void sv_done(void)
{
	close(SV->fd);
	fd_unwatch(SV->fd);
	SV->fd = -1;
	waitpid(SV->pid, NULL, 0);
	SV->pid = 0;
	SV->track = -1;
	if (SV->quit_after)
		win_close(sv_win);
	else
		win_redraw(sv_win);
}

/* a line from floppysaver -m */
static void sv_line(const char *l)
{
	char *p = (char *)l + 2, n[8];
	int v;

	switch (l[0]) {
	case 't':
		SV->track = pnum(&p);
		v = pnum(&p);
		put_num(n, SV->track + 1, 0);
		SET(SV->msg, "Formatting: track ", n, " of 80", v ? " (bad sectors found)" : "");
		sv_status_area();
		break;
	case 'm':
		SV->track = -1;
		sv_status("Making the Mac disk...");
		break;
	case 'h':
		strncpy(SV->how, p, sizeof(SV->how) - 1);
		break;
	case 'd':
		v = pnum(&p);
		put_num(n, v, 0);
		SET(SV->msg, "\"", SV->name, "\" is ready: ", SV->sides == 1 ? "400K" : "800K", ", ");
		if (v)
			ADD(SV->msg, n, v == 1 ? " bad sector set aside." : " bad sectors set aside.");
		else
			ADD(SV->msg, "no bad sectors.");
		break;
	case 'e':
		SET(SV->msg, p);
		break;
	}
}

static void sv_read(void)
{
	char b[64];
	int n = read(SV->fd, b, sizeof(b)), i;

	if (n <= 0) {			/* it's finished */
		sv_done();
		return;
	}
	for (i = 0; i < n; i++) {
		if (b[i] != '\n') {
			if (SV->rn < (int)sizeof(SV->rbuf) - 1)
				SV->rbuf[SV->rn++] = b[i];
			continue;
		}
		SV->rbuf[SV->rn] = 0;
		SV->rn = 0;
		sv_line(SV->rbuf);
	}
}

static int sv_disk_in(void)
{
	char dev[] = "/dev/fd0";
	int fd, st = 0;

	dev[7] = '0' + SV->drive;
	fd = open(dev, O_RDONLY | O_NONBLOCK);
	if (fd >= 0) {
		ioctl(fd, MACFD_STATUS, &st);
		close(fd);
	}
	return st & 1;
}

static void sv_erase_ok(int yes)
{
	int p[2];
	char d[2] = { '0', 0 };

	if (!SV)
		return;
	if (!yes) {
		sv_status("");
		return;
	}
	if (pipe(p) < 0)
		return;
	d[0] = '0' + SV->drive;
	SV->how[0] = 0;
	SV->rn = 0;
	SV->pid = vfork();
	if (SV->pid == 0) {
		dup2(p[1], 1);
		dup2(p[1], 2);
		close(p[0]);
		close(p[1]);
		execl("/bin/floppysaver", "floppysaver", "-m", SV->sides == 1 ? "-4" : "-8", "-n",
		      SV->name, d, (char *)0);
		_exit(127);
	}
	close(p[1]);
	if (SV->pid < 0) {
		close(p[0]);
		SV->pid = 0;
		return;
	}
	SV->fd = p[0];
	fcntl(SV->fd, F_SETFD, FD_CLOEXEC);
	fd_watch(SV->fd, sv_read);
	SV->track = 0;
	sv_status("Formatting...");
}

static void sv_format(void)
{
	int n = strlen(SV->name);

	if (SV->pid > 0)
		return;
	if (!n || n > 27 || strchr(SV->name, ':')) {
		sv_status("Give the disk a name (at most 27 characters).");
		return;
	}
	if (!sv_disk_in()) {
		sv_status(SV->drive ? "Insert a disk in the external drive." :
			  "Insert a disk in the internal drive.");
		return;
	}
	alert(SV->drive ? "Erase the disk in the external drive, and everything on it?" :
	      "Erase the disk in the internal drive, and everything on it?", "Cancel", "Erase",
	      sv_erase_ok);
}

static void sv_quit(struct win *w)
{
	if (SV->pid > 0) {		/* (when the disk's done) */
		SV->quit_after = 1;
		sv_status("Floppy Saver quits when the disk is done.");
		return;
	}
	win_close(w);
}

static void sv_click(struct win *w, int x, int y, int dbl)
{
	int k;

	if (SV->pid > 0) {
		if (y >= SV_BTN_Y && y < SV_BTN_Y + 20 && x >= SV_QUIT_X && x < SV_QUIT_X + 84)
			SV->held = SV_QUIT_X;
		win_redraw(w);
		return;
	}
	if (x >= SV_X && x < SV_W - 16 && y >= SV_NAME_Y && y < SV_NAME_Y + 20) {	/* (the name) */
		tbox_down(&SV->nf, w->x + SV_X + 4, w->x + x, w->y + y);
		SV->ndrag = 1;
		win_redraw(w);
		return;
	}
	for (k = 0; k < 2; k++) {
		int rx = SV_X + 110 * k;

		if (x < rx || x >= rx + 90)
			continue;
		if (y >= SV_DRIVE_Y && y < SV_DRIVE_Y + 14 && SV->have[k])
			SV->drive = k;
		if (y >= SV_SIZE_Y && y < SV_SIZE_Y + 14)
			SV->sides = 2 - k;
	}
	if (y >= SV_BTN_Y && y < SV_BTN_Y + 20) {
		if (x >= SV_FMT_X && x < SV_FMT_X + 84)
			SV->held = SV_FMT_X;
		else if (x >= SV_QUIT_X && x < SV_QUIT_X + 84)
			SV->held = SV_QUIT_X;
	}
	win_redraw(w);
}

/* (a selection dragged in the name) */
static void sv_tick(struct win *w)
{
	if (!SV->ndrag)
		return;
	if (!button)
		SV->ndrag = 0;
	else if (nf_drag(&SV->nf, tbox_index(&SV->nf, mx - w->x - SV_X - 4)))
		win_redraw(w);
}

static void sv_up(struct win *w, int x, int y)
{
	int b = SV->held;

	SV->ndrag = 0;
	if (!b)
		return;
	SV->held = 0;
	win_redraw(w);
	x -= w->x;
	y -= w->y;
	if (y >= SV_BTN_Y && y < SV_BTN_Y + 20 && x >= b && x < b + 84) {
		if (b == SV_FMT_X)
			sv_format();
		else
			sv_quit(w);
	}
}

static void sv_key(struct win *w, const char *s, int n)
{
	if (s[0] == '\r' || s[0] == '\n')
		sv_format();
	else if (s[0] == 'Q' - '@' || s[0] == 'W' - '@')
		sv_quit(w);
	else if (SV->pid > 0)
		return;
	else
		tbox_keys(&SV->nf, s, n, ":");	/* (a Mac disk's name: no colon) */
	win_redraw(w);
}

static void sv_close(struct win *w)
{
	if (SV->pid > 0) {		/* (closed from the menu: let it finish) */
		fd_unwatch(SV->fd);
		close(SV->fd);
	}
	free(SV);
	SV = NULL;
	sv_win = NULL;
	release_drives();
}

static const struct win_ops sv_ops = { sv_draw, sv_key, sv_close, sv_click, sv_tick, NULL, sv_up,
	.app = "FloppySaver" };

static void floppysaver(void)
{
	struct win *w;
	int i;

	if (sv_win) {
		if (sv_win->tile)
			restore_tile(sv_win);
		else
			win_raise(sv_win);
		return;
	}
	hold_drives();
	SV = calloc(1, sizeof(*SV));
	w = new_win(SV_W, SV_H, "FloppySaver", &sv_ops);
	if (!SV || !w) {
		free(SV);
		free(w);
		SV = NULL;
		release_drives();
		return;
	}
	for (i = 0; i < 2; i++)
		SV->have[i] = !access(i ? "/dev/fd1" : "/dev/fd0", F_OK);
	SV->drive = SV->have[0] ? 0 : 1;
	SV->sides = 2;
	SV->track = -1;
	SV->fd = -1;
	strcpy(SV->name, "Untitled");
	nf_init(&SV->nf, SV->name, sizeof(SV->name));
	SV->nf.a = 0;			/* (all of it selected) */
	w->data = SV;
	sv_win = w;
	center_new(w);
	win_add(w);
}

#endif

/* ---- NugEdit: the text editor ---- */

/*
 * As the Plus desktop's NugEdit (desktop/nugedit.c): one document in each
 * window, File and Edit menus in a strip across its top, the text in the
 * fixed font wrapped at the window's edge, a scroll bar; Undo and Redo
 * back and forth through the last changes, Cut, Copy and Paste through
 * /tmp/.clipboard, Find; Open and Save As list a disk's files: the RAM
 * disk, Mac floppies (hfsd's), and for opening, the Nugget disk.
 *
 * Keys: Command is the Mac's Ctrl (Command-S arrives as ^S); Shift with
 * the arrows selects, Command with them goes to the line's ends or the
 * text's (the console's shift state, asked for at each key: TIOCLINUX 6).
 *
 * The text is a gap buffer. After a change the rows are laid out and only
 * the ones that differ from what's shown are drawn again; a scroll moves
 * the rows that stay.
 */
/* rounded buttons (NugEdit's alerts and file dialog, Force Quit) */
static void rrect(int x, int y, int w, int h)
{
	fill(x + 2, y, x + w - 2, y + 1, BLACK);
	fill(x + 2, y + h - 1, x + w - 2, y + h, BLACK);
	fill(x, y + 2, x + 1, y + h - 2, BLACK);
	fill(x + w - 1, y + 2, x + w, y + h - 2, BLACK);
	fill(x + 1, y + 1, x + 2, y + 2, BLACK);
	fill(x + w - 2, y + 1, x + w - 1, y + 2, BLACK);
	fill(x + 1, y + h - 2, x + 2, y + h - 1, BLACK);
	fill(x + w - 2, y + h - 2, x + w - 1, y + h - 1, BLACK);
}

/* a button: rounded, the default ringed; down: inverted; grayed (en 0) */
static void rbutton(int x, int y, int w, int h, const char *t, int def, int down, int en)
{
#ifdef COLOR8
	button8(x, y, w, h, t, def, down, en);
	return;
#endif
	fill(x + 1, y + 1, x + w - 1, y + h - 1, down ? BLACK : WHITE);
	rrect(x, y, w, h);
	if (def) {
		rrect(x - 3, y - 3, w + 6, h + 6);
		rrect(x - 4, y - 4, w + 8, h + 8);
	}
	text(x + (w - str_w(t)) / 2, y + (h - font_h) / 2, t, down ? WHITE : BLACK);
	if (!en)
		fill(x + 1, y + 1, x + w - 1, y + h - 1, DIM);
}

#ifdef EDITOR
#define NE_MAXR	27		/* rows and columns at most (the screen's) */
#define NE_MAXC	86
#ifdef APPMENUS
#define NE_STRIP	0	/* (its File and Edit the menu bar's: no strip) */
#else
#define NE_STRIP	1
#endif
#define NE_MB	18		/* the menu strip, its line at the bottom */
#if !NE_STRIP
#undef NE_MB
#define NE_MB	1
#endif
#define NE_SBW	16
#define NE_TY	(NE_MB + 2)	/* the first row of text */
/* line numbers (Edit > Show Line Numbers): a gutter of NE_GUT cells at the
 * rows' left, the line's number where a line starts (a wrapped line's
 * rows after its first: blank) -- part of each row's cells, so it's drawn,
 * scrolled and compared with them */
#define NE_GUT	5
#define GUT	(ne_lnums ? NE_GUT : 0)
#define NE_TB	(NE_MAXC + 2 + NE_GUT)	/* a row's cells, the gutter's too */
static int ne_lnums;
#ifdef MMUMAC
#define POOLMAX	262144		/* what Undo may keep of the text it changed */
#define MAXOPS	512
#else
#define POOLMAX	16384		/* what Undo may keep of the text it changed */
#define MAXOPS	64
#endif
#define CLIP	"/tmp/.clipboard"
#define EDGE	1000		/* a selection on to the right edge */

enum { C_NONE, C_TYPE, C_BACK, C_FWD };	/* how a change was made: runs merge */

typedef struct {
	int pos, len, off;
	u8 ins, start, kind;
} Op;

struct ed {
	char *buf;
	int g0, g1, cap;		/* the gap: buf[g0..g1) */
	unsigned text_gen;
	int cur, anchor;		/* the insertion point, the selection's other end */
	int doc_drive;			/* -1: doc_path a Unix path; else that floppy */
	char doc_path[160];
	Op ops[MAXOPS];
	int nops, curop, saved_at, next_start, last_kind;
	char *pool;
	int poolcap;
	int top, shown_top, cols, rows, tw;
	int starts[NE_MAXR + 1];
	int lay_top, lay_cols, lay_rows;
	unsigned lay_gen;
	/*
	 * What's changed since the last layout (lay_lo: from there on) and the
	 * last refresh (ref_lo..ref_hi, now's positions; ref_delta: the length
	 * it gained), so only the rows near a change are looked at again: a key
	 * was every row laid out, rendered and compared.
	 */
	int lay_lo, ref_lo, ref_hi, ref_delta;
	struct { char valid; short n, c0, c1; int a, b; char t[NE_TB]; } shown[NE_MAXR];
	int lnum[NE_MAXR + 1];		/* each row's line number (0: a wrapped line's rest) */
	int ln_pos, ln_n, ln_lo;	/* ln_n lines end before ln_pos; changes from ln_lo on */
	int caret_on, caret_row, caret_col, thumb_drawn, goal, strip_inv;
	int tl_gen, tl_n;		/* (the text's lines, as of text_gen tl_gen - 1: 0 not counted) */
	long long caret_at;
	char find_s[64];
	int serial;
	void (*then)(struct win *w, int ok);	/* after a Save (or not) asked for */
	int clicks, last_pos;
	long long last_click;
	int sel_drag, a0, a1, sb_held;	/* dragging a selection; the scroll bar */
	long long held_at;
};

static int tolower_(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static struct ed *E;			/* the one being worked on */
static struct win *EW;
static int ne_serial;

#define LEN	(E->cap - (E->g1 - E->g0))
#define SEL0	(E->cur < E->anchor ? E->cur : E->anchor)
#define SEL1	(E->cur < E->anchor ? E->anchor : E->cur)
#define DIRTY	(E->curop != E->saved_at)

static void ne_use(struct win *w)
{
	EW = w;
	E = w->data;
}

/* ---- the text: a gap buffer ---- */

static int at(int i)
{
	return (u8)E->buf[i < E->g0 ? i : i + E->g1 - E->g0];
}

static void gap_to(int p)
{
	if (p < E->g0) {
		memmove(E->buf + E->g1 - (E->g0 - p), E->buf + p, E->g0 - p);
		E->g1 -= E->g0 - p;
		E->g0 = p;
	} else if (p > E->g0) {
		memmove(E->buf + E->g0, E->buf + E->g1, p - E->g0);
		E->g1 += p - E->g0;
		E->g0 = p;
	}
}

static int room(int n)
{
	int nc, tail = E->cap - E->g1;
	char *nb;

	if (E->g1 - E->g0 >= n)
		return 1;
	nc = E->cap + n + 512 + LEN / 8;
	if (!(nb = realloc(E->buf, nc))) {
		nc = E->cap + n;
		if (!(nb = realloc(E->buf, nc)))
			return 0;
	}
	memmove(nb + nc - tail, nb + E->g1, tail);
	E->buf = nb;
	E->g1 = nc - tail;
	E->cap = nc;
	return 1;
}

/* the text changed at p: ins added, del taken away (layout, ne_refresh) */
static void ed_changed(int p, int ins, int del)
{
	if (p < E->lay_lo)
		E->lay_lo = p;
	if (p < E->ln_lo)
		E->ln_lo = p;
	if (E->ref_hi >= p && E->ref_hi != 0x7fffffff)	/* (the changed part moves with it) */
		E->ref_hi = ins ? E->ref_hi + ins : max(p, E->ref_hi - del);
	if (p < E->ref_lo)
		E->ref_lo = p;
	if (p + ins > E->ref_hi)
		E->ref_hi = p + ins;
	E->ref_delta += ins - del;
}

/* all of it new (a file read, a new document) */
static void ed_all_changed(void)
{
	E->lay_lo = 0;
	E->ln_lo = 0;
	E->ref_lo = 0;
	E->ref_hi = 0x7fffffff;
}

static int raw_ins(int p, const char *s, int n)
{
	if (!room(n))
		return 0;
	gap_to(p);
	memcpy(E->buf + E->g0, s, n);
	E->g0 += n;
	E->text_gen++;
	ed_changed(p, n, 0);
	return 1;
}

static void raw_del(int p, int n)
{
	gap_to(p);
	E->g1 += n;
	E->text_gen++;
	ed_changed(p, 0, n);
}

static void copy_out(int p, int n, char *d)
{
	while (n-- > 0)
		*d++ = at(p++);
}

/* ---- Undo ---- */

static int pool_end(void)
{
	return E->nops ? E->ops[E->nops - 1].off + E->ops[E->nops - 1].len : 0;
}

static void forget_all(void)
{
	E->nops = E->curop = 0;
	E->next_start = 1;
}

static void drop_oldest(void)
{
	int k = 1, n, i;

	while (k < E->nops && !E->ops[k].start)
		k++;
	n = k < E->nops ? E->ops[k].off : pool_end();
	memmove(E->pool, E->pool + n, pool_end() - n);
	memmove(E->ops, E->ops + k, (E->nops - k) * sizeof(Op));
	E->nops -= k;
	E->curop -= k;
	E->saved_at = E->saved_at >= k ? E->saved_at - k : -1;
	for (i = 0; i < E->nops; i++)
		E->ops[i].off -= n;
}

static int pool_room(int n)
{
	int want;

	while (E->nops && (pool_end() + n > POOLMAX || E->nops >= MAXOPS))
		drop_oldest();
	want = pool_end() + n;
	if (want > E->poolcap) {
		int nc = E->poolcap ? E->poolcap * 2 : 1024;
		char *np;

		while (nc < want)
			nc *= 2;
		if (nc > POOLMAX)
			nc = POOLMAX;
		if (!(np = realloc(E->pool, nc)))
			return 0;
		E->pool = np;
		E->poolcap = nc;
	}
	return 1;
}

static void note(int ins, int p, const char *s, int n, int kind)
{
	Op *o = E->curop ? &E->ops[E->curop - 1] : NULL;

	if (E->nops > E->curop) {
		E->nops = E->curop;
		if (E->saved_at > E->curop)
			E->saved_at = -1;
	}
	if (n > POOLMAX) {
		forget_all();
		E->saved_at = -1;
		return;
	}
	if (o && !E->next_start && kind != C_NONE && o->kind == kind && E->saved_at != E->curop &&
	    pool_end() + n <= POOLMAX &&
	    ((kind == C_TYPE && p == o->pos + o->len) || (kind == C_BACK && p + n == o->pos) ||
	     (kind == C_FWD && p == o->pos))) {
		if (!pool_room(n) || o != &E->ops[E->curop - 1])
			goto fresh;
		if (kind == C_BACK) {
			memmove(E->pool + o->off + n, E->pool + o->off, o->len);
			copy_out(p, n, E->pool + o->off);
			o->pos = p;
		} else if (s)
			memcpy(E->pool + o->off + o->len, s, n);
		else
			copy_out(p, n, E->pool + o->off + o->len);
		o->len += n;
		return;
	}
fresh:
	if (!pool_room(n)) {
		forget_all();
		E->saved_at = -1;
		return;
	}
	o = &E->ops[E->nops++];
	E->curop = E->nops;
	o->pos = p;
	o->len = n;
	o->off = E->nops > 1 ? E->ops[E->nops - 2].off + E->ops[E->nops - 2].len : 0;
	o->ins = ins;
	o->kind = kind;
	o->start = E->next_start || E->nops == 1;
	E->next_start = 0;
	if (s)
		memcpy(E->pool + o->off, s, n);
	else
		copy_out(p, n, E->pool + o->off);
}

static void no_memory(void)
{
	alert("There isn't enough memory for that.\nClose a window, then try again.", "OK", NULL, NULL);
}

static int doc_ins(int p, const char *s, int n, int kind)
{
	if (!n)
		return 1;
	if (!raw_ins(p, s, n)) {
		no_memory();
		return 0;
	}
	note(1, p, s, n, kind);
	return 1;
}

static void doc_del(int p, int n, int kind)
{
	if (n <= 0)
		return;
	note(0, p, NULL, n, kind);
	raw_del(p, n);
}

static void undo(void)
{
	Op *o;

	if (!E->curop)
		return;
	do {
		o = &E->ops[E->curop - 1];
		if (o->ins) {
			raw_del(o->pos, o->len);
			E->cur = E->anchor = o->pos;
		} else {
			if (!raw_ins(o->pos, E->pool + o->off, o->len)) {
				no_memory();
				break;
			}
			E->anchor = o->pos;
			E->cur = o->pos + o->len;
		}
		E->curop--;
	} while (!o->start && E->curop);
	E->last_kind = C_NONE;
	E->next_start = 1;
}

static void redo(void)
{
	Op *o;

	if (E->curop >= E->nops)
		return;
	do {
		o = &E->ops[E->curop];
		if (o->ins) {
			if (!raw_ins(o->pos, E->pool + o->off, o->len)) {
				no_memory();
				break;
			}
			E->cur = E->anchor = o->pos + o->len;
		} else {
			raw_del(o->pos, o->len);
			E->cur = E->anchor = o->pos;
		}
		E->curop++;
	} while (E->curop < E->nops && !E->ops[E->curop].start);
	E->last_kind = C_NONE;
	E->next_start = 1;
}

/* ---- lines on the screen ---- */

static int next_line(int s)
{
	int i = s, col = 0, sp = -1, n = LEN, c, w;

	while (i < n) {
		c = at(i);
		if (c == '\n')
			return i + 1;
		w = c == '\t' ? 8 - col % 8 : 1;
		if (col + w > E->cols) {
			if (c == ' ' || c == '\t')
				return i + 1;
			if (sp >= 0)
				return sp + 1;
			return i > s ? i : i + 1;
		}
		if (c == ' ' || c == '\t')
			sp = i;
		col += w;
		i++;
	}
	return n;
}

static int after(int s)
{
	int n;

	if (s < 0 || s >= LEN)
		return -1;
	n = next_line(s);
	return n < LEN || at(LEN - 1) == '\n' ? n : -1;
}

static int line_start_of(int p)
{
	int s = p, n, len = LEN;

	while (s > 0 && at(s - 1) != '\n')
		s--;
	for (;;) {
		n = next_line(s);
		if (n > p || n == s)
			return s;
		if (n == p && n == len && at(len - 1) != '\n')
			return s;
		s = n;
	}
}

static int prev_line(int s)
{
	int p = s - 1, t, n;

	while (p > 0 && at(p - 1) != '\n')
		p--;
	for (t = p; (n = next_line(t)) < s && n > t; t = n)
		;
	return t;
}

static int row_limit(int a)
{
	int b = after(a);

	return b >= 0 ? b - 1 : LEN;
}

static int col_of(int a, int p)
{
	int col = 0;

	for (; a < p; a++)
		col += at(a) == '\t' ? 8 - col % 8 : 1;
	return col;
}

static int pos_at_col(int a, int c)
{
	int lim = row_limit(a), i = a, col = 0, w;

	while (i < lim) {
		w = at(i) == '\t' ? 8 - col % 8 : 1;
		if (col + w > c) {
			if (w > 1 && c - col > w / 2)
				i++;
			return i;
		}
		col += w;
		i++;
	}
	return i;
}

/* the lines that end before the top row: counted from where they were
 * last, or from the start if the text changed before there */
static int top_line(void)
{
	int p = E->top, i;

	if (E->ln_lo < E->ln_pos || E->ln_pos > LEN) {
		E->ln_pos = 0;
		E->ln_n = 0;
	}
	if (p >= E->ln_pos) {
		for (i = E->ln_pos; i < p; i++)
			E->ln_n += at(i) == '\n';
	} else
		for (i = p; i < E->ln_pos; i++)
			E->ln_n -= at(i) == '\n';
	E->ln_pos = p;
	E->ln_lo = 0x7fffffff;
	return E->ln_n;
}

/* each row's line number, the rows laid out */
static void lnums_now(void)
{
	int r, i, n;

	if (!ne_lnums)
		return;
	n = top_line() + 1;
	for (r = 0; r < E->rows; r++) {
		int a = E->starts[r];

		if (a < 0) {
			E->lnum[r] = 0;
			continue;
		}
		if (r > 0 && E->starts[r - 1] >= 0)
			for (i = E->starts[r - 1]; i < a; i++)
				n += at(i) == '\n';
		E->lnum[r] = a == 0 || at(a - 1) == '\n' ? n : 0;
	}
}

static void layout(void)
{
	int r = 0;

	if (E->top == E->lay_top && E->text_gen == E->lay_gen && E->cols == E->lay_cols &&
	    E->rows == E->lay_rows)
		return;
	/* (only the text changed: the rows whose break looks at nothing from
	 * lay_lo on kept -- a row's scan reads at most cols + 1 characters) */
	if (E->top == E->lay_top && E->cols == E->lay_cols && E->rows == E->lay_rows)
		while (r < E->rows && E->starts[r] >= 0 && E->starts[r] + E->cols + 1 < E->lay_lo)
			r++;
	E->starts[0] = E->top;
	for (; r < E->rows; r++)
		E->starts[r + 1] = after(E->starts[r]);
	E->lay_lo = 0x7fffffff;
	E->lay_top = E->top;
	E->lay_gen = E->text_gen;
	E->lay_cols = E->cols;
	E->lay_rows = E->rows;
	lnums_now();
}

static void fix_top(void)
{
	/* (a change past what decides the top row's start: kept as it is) */
	if (E->top == E->lay_top && E->cols == E->lay_cols &&
	    (E->text_gen == E->lay_gen || E->lay_lo > E->top + E->cols + 1))
		return;
	E->top = line_start_of(E->top);
}

static int row_of(int p)
{
	int r, b;

	for (r = 0; r < E->rows && E->starts[r] >= 0; r++) {
		b = E->starts[r + 1] >= 0 ? E->starts[r + 1] : LEN;
		if (p >= E->starts[r] && (p < b || (p == b && E->starts[r + 1] < 0)))
			return r;
	}
	return -1;
}

/* a row's cells: a blank (the margin), then the characters, tabs as spaces */
static int render(int a, int b, char *t)
{
	int n = 1, i, c;

	t[0] = ' ';
	for (i = a; i < b && n < NE_MAXC + 1; i++) {
		c = at(i);
		if (c == '\n')
			break;
		if (c == '\t') {
			do
				t[n++] = ' ';
			while ((n - 1) % 8 && n < NE_MAXC + 1);
		} else
			t[n++] = c < 32 || c == 127 ? '?' : c;
	}
	return n;
}

/* row r as it is now: its cells, and the selection's (c0 == c1: none) */
static int row_now(int r, char *t, int *c0, int *c1)
{
	int n = 0, a = E->starts[r], s0 = SEL0, s1 = SEL1, g = GUT;

	*c0 = *c1 = 0;
	if (a < 0)
		return 0;
	{
		int b = E->starts[r + 1] >= 0 ? E->starts[r + 1] : LEN;

		n = render(a, b, t + g) + g;
		if (g) {		/* (its number, right-aligned; blank on a line's rest) */
			int k, v = E->lnum[r];

			memset(t, ' ', g);
			for (k = g - 1; v > 0 && k >= 0; k--, v /= 10)
				t[k] = '0' + v % 10;
		}
		if (s0 != s1 && s0 < b && s1 > a) {
			*c0 = g + 1 + col_of(a, s0 > a ? s0 : a);
			*c1 = s1 >= b && E->starts[r + 1] >= 0 ? EDGE : g + 1 + col_of(a, s1 < b ? s1 : b);
			if (*c0 > n)
				*c0 = n;
			if (*c1 != EDGE && *c1 > n)
				*c1 = n;
			if (*c0 == *c1)
				*c0 = *c1 = 0;
		}
	}
	return n;
}

/* ---- drawing ---- */

static const char *const ne_titles[2] = { "File", "Edit" };

static int ne_title_x(int t)
{
	return t ? 4 + str_w(ne_titles[0]) + 16 : 4;
}

static int ne_title_w(int t)
{
	return str_w(ne_titles[t]) + 16;
}

static const u16 up_arrow[9] = { 0x0400, 0x0A00, 0x1100, 0x2080, 0x4040, 0xF1E0, 0x1100, 0x1100, 0x1F00 };
static const u16 down_arrow[9] = { 0x1F00, 0x1100, 0x1100, 0xF1E0, 0x4040, 0x2080, 0x1100, 0x0A00, 0x0400 };

/* where the thumb is in a bar of h from y: pos of 0..range (-1: none) */
static int thumb_px(int y, int h, long pos, long range)
{
	int th = h - 2 * NE_SBW;

	if (range <= 0 || th < NE_SBW)
		return -1;
	if (pos > range)
		pos = range;
	return y + NE_SBW + (int)((long)(th - NE_SBW) * pos / range);
}

/* (each part drawn once, as it is: on the screen itself, the bar white
 * first and then its gray and thumb over it was seen -- it flashed) */
static void draw_vsb(int x, int y, int h, int thumb)
{
	int t0 = y + NE_SBW, t1 = y + h - NE_SBW;	/* (the track) */

	rect(x, y, NE_SBW, h, BLACK);
	fill(x + 1, y + 1, x + NE_SBW - 1, y + NE_SBW - 1, WHITE);
	fill(x + 1, t1 + 1, x + NE_SBW - 1, y + h - 1, WHITE);
	fill(x, t0 - 1, x + NE_SBW, t0, BLACK);
	fill(x, t1, x + NE_SBW, t1 + 1, BLACK);
	blit(x + 3, y + 3, 11, 9, up_arrow, P_SET);
	blit(x + 3, y + h - NE_SBW + 3, 11, 9, down_arrow, P_SET);
	if (thumb < 0) {
		fill(x + 1, t0, x + NE_SBW - 1, t1, WHITE);
		return;
	}
	fill(x + 1, t0, x + NE_SBW - 1, thumb, GRAY);
	fill(x + 1, thumb + 1, x + NE_SBW - 1, thumb + NE_SBW - 1, WHITE);
	rect(x, thumb, NE_SBW, NE_SBW, BLACK);
	fill(x + 1, thumb + NE_SBW, x + NE_SBW - 1, t1, GRAY);
}

/* the thumb's place (the window's terms; -1 none: it all shows): by lines,
 * the top row's of all but the last screenful -- by characters, the top's
 * never reached the end, and the thumb stopped short of the bottom */
static int main_thumb(void)
{
	int range, i;

	if (E->top == 0 && E->starts[E->rows] < 0)
		return -1;
	if (E->tl_gen != E->text_gen + 1) {
		E->tl_n = 1;
		for (i = 0; i < LEN; i++)
			E->tl_n += at(i) == '\n';
		E->tl_gen = E->text_gen + 1;
	}
	range = E->tl_n - E->rows;
	if (E->starts[E->rows] < 0 || range < 1)	/* (the end showing: the bottom) */
		return thumb_px(NE_MB - 1, EW->h - NE_MB + 1, 1, 1);
	return thumb_px(NE_MB - 1, EW->h - NE_MB + 1, top_line(), range);
}

static void ne_draw(struct win *w, struct rect r)
{
	int x = w->x, y = w->y, t, row;

	ne_use(w);
	layout();
	/*
	 * (Not all of r filled white first: the rows' cells are drawn with
	 * their ground, so only what they don't cover is filled -- a line
	 * blanked and then written again, a key's worth, flashed as you typed.)
	 */
	fill(r.x0, r.y0, r.x1, min(r.y1, y + NE_TY), WHITE);
	fill(r.x0, max(r.y0, y + NE_TY + E->rows * FH), r.x1, r.y1, WHITE);
	/* the strip: File and Edit */
	if (NE_STRIP && r.y0 < y + NE_MB) {
		fill(x, y + NE_MB - 1, x + w->w, y + NE_MB, BLACK);
		for (t = 0; t < 2; t++) {
			int tx = x + ne_title_x(t), inv = t == E->strip_inv;

			if (inv)
				fill(tx, y, tx + ne_title_w(t), y + NE_MB - 1, BLACK);
			text(tx + 8, y + (NE_MB - 1 - font_h) / 2, ne_titles[t], inv ? WHITE : BLACK);
		}
	}
	/* the rows */
	for (row = 0; row < E->rows; row++) {
		char tt[NE_TB];
		int ry = y + NE_TY + row * FH, n, c0, c1;

		if (ry >= r.y1 || ry + FH <= r.y0)
			continue;
		n = row_now(row, tt, &c0, &c1);
		if (c0 == c1)
			frow(x, ry, tt, n, 0);
		else {
			int e = c1 < n ? c1 : n;

			frow(x, ry, tt, c0, 0);
			frow(x + c0 * FW, ry, tt + c0, e - c0, 1);
			if (c1 < n)
				frow(x + c1 * FW, ry, tt + c1, n - c1, 0);
		}
		/* (past its text: the selection's black to the edge, or white) */
		fill(x + n * FW, ry, x + E->tw, ry + FH, c1 == EDGE ? BLACK : WHITE);
	}
	/* the caret */
	if (E->caret_on && E->caret_row >= 0) {
		int cx = x + (GUT + 1 + E->caret_col) * FW - 1, cy = y + NE_TY + E->caret_row * FH;

		fill(cx, cy, cx + 1, cy + FH, INVERT);
	}
	if (r.x1 > x + E->tw) {		/* (its thumb kept in the window's terms: on the screen, there) */
		E->thumb_drawn = main_thumb();
		draw_vsb(x + E->tw, y + NE_MB - 1, w->h - NE_MB + 1, E->thumb_drawn >= 0 ? E->thumb_drawn + y : -1);
	}
}

/* part of the window drawn again: straight, if nothing's in front of it */
static void ne_paint(struct rect r)
{
	r = r_and(r, w_content(EW));
	if (r_empty(r) || quiet() || EW->tile)
		return;
	if (w_clear(EW)) {
		struct rect old = clip;

		ptr_hide_r(r);
		clip = r;
		ne_draw(EW, r);
		clip = old;
	} else
		repaint(r);
}

static struct rect row_rect(int r)
{
	return R(EW->x, EW->y + NE_TY + r * FH, EW->x + E->tw, EW->y + NE_TY + (r + 1) * FH);
}

/* the caret's column in row r inverted (on or off), straight if it can be */
static void caret_xor(int r, int c)
{
	int cx = EW->x + (GUT + 1 + c) * FW - 1, cy = EW->y + NE_TY + r * FH;
	struct rect cr = R(cx, cy, cx + 1, cy + FH);

	if (quiet() || EW->tile)
		return;
	if (w_clear(EW)) {
		ptr_hide_r(cr);
		fill(cx, cy, cx + 1, cy + FH, INVERT);
	} else
		ne_paint(cr);		/* (ne_draw: as caret_on says) */
}

/* the window brought up to date: the rows that differ from what's shown */
static void ne_refresh(void)
{
	int r, k, oldr, oldc, newr, moved;

	if (E->top > LEN)
		E->top = LEN;
	fix_top();
	layout();
	/* scrolled: the rows that stay, moved (when they all show) */
	if (E->shown_top >= 0 && E->top != E->shown_top && !quiet() && w_clear(EW)) {
		for (k = 1; k < E->rows && E->starts[k] != E->shown_top; k++)
			;
		if (k >= E->rows) {
			int s = E->shown_top;

			for (k = 1; k < E->rows; k++)
				if ((s = after(s)) == E->top)
					break;
			k = k < E->rows ? -k : 0;
		}
		if (k) {
			int m = k > 0 ? k : -k, y0 = EW->y + NE_TY, bytes = E->tw / 8, y;

			ptr_hide_r(w_content(EW));
			if (k > 0) {
				for (y = y0 + (E->rows - m) * FH - 1; y >= y0; y--)
					memcpy(fb + (y + m * FH) * STRIDE + (EW->x >> 3),
					       fb + y * STRIDE + (EW->x >> 3), bytes * sizeof(pixb));
				memmove(&E->shown[m], &E->shown[0], (E->rows - m) * sizeof(E->shown[0]));
				for (r = 0; r < m; r++)
					E->shown[r].valid = 0;
			} else {
				for (y = y0; y < y0 + (E->rows - m) * FH; y++)
					memcpy(fb + y * STRIDE + (EW->x >> 3),
					       fb + (y + m * FH) * STRIDE + (EW->x >> 3), bytes * sizeof(pixb));
				memmove(&E->shown[0], &E->shown[m], (E->rows - m) * sizeof(E->shown[0]));
				for (r = E->rows - m; r < E->rows; r++)
					E->shown[r].valid = 0;
			}
			if (E->caret_on && E->caret_row >= 0) {
				E->caret_row += k;	/* (its pixels moved too) */
				if (E->caret_row < 0 || E->caret_row >= E->rows)
					E->caret_on = 0;
			}
			/* (the last few pixels, past the whole bytes copied) */
			ne_paint(R(EW->x + bytes * 8, y0, EW->x + E->tw, y0 + E->rows * FH));
		} else
			for (r = 0; r < E->rows; r++)
				E->shown[r].valid = 0;
	}
	E->shown_top = E->top;
	/*
	 * The caret where it's to be first, so a row drawn again draws it
	 * there; a row that isn't, only its caret's column inverted (it was
	 * the row drawn three times a key: the text, the caret off, on).
	 */
	{
		int want = EW == front() && E->cur == E->anchor;

		oldr = E->caret_on ? E->caret_row : -1;
		oldc = E->caret_col;
		newr = want ? row_of(E->cur) : -1;
		E->caret_on = newr >= 0;
		E->caret_row = newr;
		E->caret_col = newr >= 0 ? col_of(E->starts[newr], E->cur) : -1;
		moved = oldr != newr || oldc != E->caret_col;
	}
	for (r = 0; r < E->rows; r++) {
		char tt[NE_TB];
		int n, c0, c1, a = E->starts[r], b = E->starts[r + 1] >= 0 ? E->starts[r + 1] : LEN;

		/* (no selection, then or now: a row wholly before the change, or
		 * after it and moved with it, is as it was) */
		if (E->shown[r].valid && a >= 0 && SEL0 == SEL1 && E->shown[r].c0 == E->shown[r].c1) {
			if (b <= E->ref_lo && a == E->shown[r].a && b == E->shown[r].b)
				continue;
			if (!ne_lnums && a >= E->ref_hi && a - E->ref_delta == E->shown[r].a &&
			    b - E->ref_delta == E->shown[r].b) {
				E->shown[r].a = a;
				E->shown[r].b = b;
				continue;
			}
		}
		n = row_now(r, tt, &c0, &c1);
		E->shown[r].a = a;
		E->shown[r].b = b;
		if (E->shown[r].valid && E->shown[r].n == n && E->shown[r].c0 == c0 &&
		    E->shown[r].c1 == c1 && !memcmp(E->shown[r].t, tt, n))
			continue;
		E->shown[r].valid = 1;
		E->shown[r].n = n;
		E->shown[r].c0 = c0;
		E->shown[r].c1 = c1;
		memcpy(E->shown[r].t, tt, n);
		ne_paint(row_rect(r));
		if (r == oldr)
			oldr = -1;	/* (drawn without it) */
		if (r == newr)
			newr = -2;	/* (drawn with it) */
	}
	if (main_thumb() != E->thumb_drawn)
		ne_paint(R(EW->x + E->tw, EW->y + NE_MB - 1, EW->x + EW->w, EW->y + EW->h));
	E->ref_lo = 0x7fffffff;	/* (all of it shown as it is now) */
	E->ref_hi = -1;
	E->ref_delta = 0;
	if (moved) {
		if (oldr >= 0)
			caret_xor(oldr, oldc);
		if (newr >= 0)
			caret_xor(newr, E->caret_col);
		if (E->caret_on)
			E->caret_at = now_ms();
	}
}

static void ne_invalidate(void)
{
	int r;

	E->caret_on = 0;
	for (r = 0; r < NE_MAXR; r++)
		E->shown[r].valid = 0;
	E->shown_top = -1;
	E->thumb_drawn = -2;
}

static void ensure_visible(void)
{
	int L, r;

	if (E->top > LEN)
		E->top = LEN;
	fix_top();
	layout();
	if (row_of(E->cur) >= 0)
		return;
	L = line_start_of(E->cur);
	if (L < E->top)
		E->top = L;
	else {
		for (r = 0; r < E->rows - 1 && L > 0; r++)
			L = prev_line(L);
		E->top = L;
	}
	layout();
}

static void scroll_rows(int n)
{
	layout();
	while (n > 0 && E->starts[E->rows] >= 0) {
		memmove(E->starts, E->starts + 1, E->rows * sizeof(int));
		E->starts[E->rows] = after(E->starts[E->rows - 1]);
		n--;
	}
	while (n < 0 && E->starts[0] > 0) {
		memmove(E->starts + 1, E->starts, E->rows * sizeof(int));
		E->starts[0] = prev_line(E->starts[1]);
		n++;
	}
	E->top = E->starts[0];
	E->lay_top = -1;
	ne_refresh();
}

/* ---- the document, its title ---- */

static const char *base_name(void)
{
	const char *p, *q;

	if (!E->doc_path[0])
		return "Untitled";
	p = strrchr(E->doc_path, E->doc_drive < 0 ? '/' : ':');
	q = p ? p + 1 : E->doc_path;
	return *q ? q : E->doc_path;
}

static void set_title(void)
{
	strncpy(EW->title, base_name(), sizeof(EW->title) - 1);
	EW->title[sizeof(EW->title) - 1] = 0;
	if (!EW->tile)
		repaint(w_title(EW));
}

static int write_all(int fd, const char *p, int n)
{
	int w;

	while (n > 0) {
		if ((w = write(fd, p, n)) <= 0)
			return -1;
		p += w;
		n -= w;
	}
	return 0;
}

static char *slurp_file(const char *path, int *len)
{
	int fd = open(path, O_RDONLY), n = 0, got;
	struct stat st;
	char *b = NULL;

	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) == 0 && (b = malloc(st.st_size + 1))) {
		while (n < st.st_size && (got = read(fd, b + n, st.st_size - n)) > 0)
			n += got;
		b[n] = 0;
		if (len)
			*len = n;
	}
	close(fd);
	return b;
}

/* the document: the file at path (a Unix one), whole */
static int load_file(const char *path, const char *name)
{
	int fd = open(path, O_RDONLY), n = 0, got, size, nc;
	struct stat st;
	char *nb, msg[160], k[12];

	msg[0] = 0;
	if (fd < 0 || fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
		cat(msg, sizeof(msg), "\"", name, "\" couldn't be opened:\n",
		    fd < 0 ? strerror(errno) : "it isn't a file", ".", (char *)0);
		if (fd >= 0)
			close(fd);
		alert(msg, "OK", NULL, NULL);
		return 0;
	}
	size = st.st_size;
	nc = size + 1024;
	if (!(nb = malloc(nc))) {
		close(fd);
		put_num(k, (size + 1023) / 1024, 0);
		cat(msg, sizeof(msg), "There isn't enough memory to open \"", name, "\"\n(", k,
		    " KB). Close a window, then try again.", (char *)0);
		alert(msg, "OK", NULL, NULL);
		return 0;
	}
	while (n < size && (got = read(fd, nb + n, size - n)) > 0)
		n += got;
	close(fd);
	free(E->buf);
	E->buf = nb;
	E->cap = nc;
	E->g0 = n;
	E->g1 = nc;
	E->text_gen++;
	ed_all_changed();
	E->cur = E->anchor = E->top = 0;
	forget_all();
	E->saved_at = 0;
	E->last_kind = C_NONE;
	return 1;
}

/* the Open and Save As dialogs start where the document is */
static int last_drive = -1;
static char last_dir[160] = "/tmp";

static void remember_dir(int drive, const char *path)
{
	char *s;

	last_drive = drive;
	strncpy(last_dir, path, sizeof(last_dir) - 1);
	s = strrchr(last_dir, drive < 0 ? '/' : ':');
	if (!s)
		return;
	if (drive >= 0 && s == strchr(last_dir, ':'))
		s[1] = 0;
	else if (s == last_dir)
		s[1] = 0;
	else
		*s = 0;
}

static char ne_tmp[32];			/* a floppy's file, through here */

static const char *ne_tmp_path(void)
{
	char *p = put_str(ne_tmp, "/tmp/.nugedit-");

	put_num(p, E->serial, 0);
	return ne_tmp;
}

static struct win *ne_by_serial(int serial);

/* open: done (ok 1) or not, then E->then */
static void opened(struct win *w, int ok_)
{
	if (E->then) {
		void (*k)(struct win *, int) = E->then;

		E->then = NULL;
		k(w, ok_);
	}
}

static char pend_path[160];		/* (the file being opened or saved) */
static int pend_drive;

static void open_done(const char *a, int serial)
{
	struct win *w = ne_by_serial(serial);
	const char *name;
	char wy[100], m[160];
	int ok_ = 0;

	if (!w)
		return;
	ne_use(w);
	name = strrchr(pend_path, ':');
	name = name ? name + 1 : pend_path;
	if (!ok(a)) {
		m[0] = 0;
		cat(m, sizeof(m), "\"", name, "\" couldn't be read:\n", field(a, 2, wy, sizeof(wy)),
		    ".", (char *)0);
		alert(m, "OK", NULL, NULL);
	} else if ((ok_ = load_file(ne_tmp_path(), name))) {
		E->doc_drive = pend_drive;
		strcpy(E->doc_path, pend_path);
		set_title();
		remember_dir(pend_drive, pend_path);
	}
	unlink(ne_tmp_path());
	ne_invalidate();
	ne_paint(w_content(EW));
	opened(w, ok_);
}

static void open_doc(int drive, const char *path)
{
	const char *name = strrchr(path, drive < 0 ? '/' : ':');
	char loc[170];

	name = name ? name + 1 : path;
	if (drive < 0) {
		int ok_ = load_file(path, name);

		if (ok_) {
			E->doc_drive = -1;
			strncpy(E->doc_path, path, sizeof(E->doc_path) - 1);
			set_title();
			remember_dir(-1, path);
		}
		ne_invalidate();
		ne_paint(w_content(EW));
		opened(EW, ok_);
		return;
	}
	strncpy(pend_path, path, sizeof(pend_path) - 1);
	pend_drive = drive;
	loc[0] = '@';
	loc[1] = '0' + drive;
	strcpy(loc + 2, path);
	unlink(ne_tmp_path());
	hfs_ask(open_done, E->serial, "c", loc, ne_tmp_path());
}

static void doc_saved(int drive, const char *path)
{
	E->doc_drive = drive;
	if (path != E->doc_path)
		strncpy(E->doc_path, path, sizeof(E->doc_path) - 1);
	E->saved_at = E->curop;
	E->next_start = 1;
	set_title();
	remember_dir(drive, E->doc_path);
	refresh_vol(drive < 0 ? 1 : 2 + drive);
}

static void save_done(const char *a, int serial)
{
	struct win *w = ne_by_serial(serial);
	char wy[100], m[160];
	int ok_ = ok(a);

	if (!w)
		return;
	ne_use(w);
	unlink(ne_tmp_path());
	if (ok_) {
		char n[2] = { '0' + pend_drive, 0 };

		hfs_ask(NULL, 0, "f", n, NULL);		/* (written out) */
		doc_saved(pend_drive, pend_path);
	} else {
		m[0] = 0;
		cat(m, sizeof(m), "It couldn't be saved:\n", field(a, 2, wy, sizeof(wy)), ".",
		    (char *)0);
		alert(m, "OK", NULL, NULL);
	}
	opened(w, ok_);
}

static void save_to(int drive, const char *path)
{
	const char *f = drive < 0 ? path : ne_tmp_path();
	int fd = open(f, O_WRONLY | O_CREAT | O_TRUNC, 0644), ok_;
	char msg[160], loc[170];

	ok_ = fd >= 0 && write_all(fd, E->buf, E->g0) == 0 &&
	      write_all(fd, E->buf + E->g1, E->cap - E->g1) == 0;
	if (fd >= 0 && close(fd) < 0)
		ok_ = 0;
	if (!ok_) {
		int e = errno;

		if (fd >= 0 && drive < 0)
			unlink(f);
		msg[0] = 0;
		if (e == EROFS)
			cat(msg, sizeof(msg), "The " SYSNM " disk can't be changed:\nsave on the RAM disk "
			    "or a floppy.", (char *)0);
		else if (e == ENOSPC)
			cat(msg, sizeof(msg), "The RAM disk is full.", (char *)0);
		else
			cat(msg, sizeof(msg), "It couldn't be saved:\n", strerror(e), ".", (char *)0);
		if (drive >= 0)
			unlink(f);
		alert(msg, "OK", NULL, NULL);
		opened(EW, 0);
		return;
	}
	if (drive < 0) {
		doc_saved(drive, path);
		opened(EW, 1);
		return;
	}
	strncpy(pend_path, path, sizeof(pend_path) - 1);
	pend_drive = drive;
	loc[0] = '@';
	loc[1] = '0' + drive;
	strcpy(loc + 2, path);
	/* (together: nothing asked after comes between) the one there out,
	 * a Mac file can't be written over; the new one in */
	hfs_ask(NULL, E->serial, "x", loc, NULL);
	hfs_ask(save_done, E->serial, "c", ne_tmp_path(), loc);
}

/* ---- NugEdit's alerts: rounded buttons, up to three ---- */

struct nalert {
	char msg[4][60];
	int lines, nb, held, cancel, ctx;
	struct { int x, y, w; const char *t; } b[3];
	void (*k)(int choice, int ctx);
};

static void na_draw(struct win *w, struct rect r)
{
	struct nalert *a = w->data;
	int i;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	for (i = 0; i < a->lines; i++)
		text(w->x + 16, w->y + 14 + i * (font_h + 2), a->msg[i], BLACK);
	for (i = 0; i < a->nb; i++)
		rbutton(w->x + a->b[i].x, w->y + a->b[i].y, a->b[i].w, 20, a->b[i].t, i == 0,
			a->held == i + 1, 1);
}

static int na_hit(struct nalert *a, int x, int y)
{
	int i;

	for (i = 0; i < a->nb; i++)
		if (x >= a->b[i].x && x < a->b[i].x + a->b[i].w && y >= a->b[i].y && y < a->b[i].y + 20)
			return i + 1;
	return 0;
}

static void na_finish(struct win *w, int choice)
{
	struct nalert *a = w->data;
	void (*k)(int, int) = a->k;
	int ctx = a->ctx;

	win_close(w);
	if (k)
		k(choice, ctx);
}

static void na_click(struct win *w, int x, int y, int dbl)
{
	struct nalert *a = w->data;

	if ((a->held = na_hit(a, x, y)))
		win_redraw(w);
}

static void na_up(struct win *w, int x, int y)
{
	struct nalert *a = w->data;
	int h = a->held;

	if (!h)
		return;
	a->held = 0;
	if (na_hit(a, x - w->x, y - w->y) == h)
		na_finish(w, h - 1);
	else
		win_redraw(w);
}

static void na_key(struct win *w, const char *s, int n)
{
	struct nalert *a = w->data;

	if (n != 1)
		return;
	if (s[0] == '\r' || s[0] == '\n')
		na_finish(w, 0);
	else if (s[0] == 033 || s[0] == '.')
		na_finish(w, a->cancel);
	else if (s[0] == 'D' - '@' && a->nb == 3)	/* Command-D: Don't Save */
		na_finish(w, 2);
}

static void na_close(struct win *w)
{
	free(w->data);
}

static const struct win_ops na_ops = { na_draw, na_key, na_close, na_click, NULL, NULL, na_up };

/* b0 the default, rightmost; b1 left of it; b2 at the left */
static void ne_alert(const char *msg, const char *b0, const char *b1, const char *b2, int cancel,
		     void (*k)(int, int), int ctx)
{
	struct nalert *a = calloc(1, sizeof(*a));
	const char *bt[3] = { b0, b1, b2 };
	struct win *w;
	int W = 300, H, i, x;

	if (!a)
		return;
	while (*msg && a->lines < 4) {
		int n = strcspn(msg, "\n");

		if (n > 59)
			n = 59;
		memcpy(a->msg[a->lines], msg, n);
		W = max(W, str_w(a->msg[a->lines]) + 32);
		a->lines++;
		msg += n;
		if (*msg == '\n')
			msg++;
	}
	if (W > SW - 20)
		W = SW - 20;
	H = 16 + a->lines * (font_h + 2) + 48;
	x = W - 16;
	for (i = 0; i < 3 && bt[i]; i++, a->nb++) {
		a->b[i].t = bt[i];
		a->b[i].w = max(70, str_w(bt[i]) + 24);
		a->b[i].y = H - 32;
		if (i == 2)
			a->b[i].x = 16;
		else {
			x -= a->b[i].w;
			a->b[i].x = x;
			x -= 14;
		}
	}
	a->cancel = cancel;
	a->k = k;
	a->ctx = ctx;
	w = new_win(W, H, "", &na_ops);
	if (!w) {
		free(a);
		return;
	}
	w->data = a;
	w->flags = WF_NOMOVE | WF_MODAL;
	center(w);
	win_add(w);
}

/* ---- Open, Save As: the disks, a folder's files ---- */

#define NL	9		/* the list: rows, their height, where */
#ifdef AMIGA
#define LH	17
#else
#define LH	15
#endif
#define LX	12
#define LY	34
#define LW	214
#define LHT	(NL * LH + 2)
#define RX	(LX + LW + 16)	/* the buttons' column */

static const u16 folder_glyph[8] = { 0x7000, 0x8FF0, 0x8010, 0x8010, 0x8010, 0x8010, 0x8010, 0xFFF0 };
static const u16 doc_glyph[11] = {
	0xFC00, 0x8600, 0x8500, 0x8780, 0x8080, 0x8080, 0x8080, 0x8080, 0x8080, 0x8080, 0xFF80
};

struct fd_vol {
	char name[32];
	int drive;			/* -1: a Unix one, under root */
	const char *root;
	int locked;
};

struct fdlg {
	int save, serial, loading;
	struct fd_vol v[4];
	int nv, vol;
	char path[160];
	struct { char name[32]; char dir; } *ents;
	int n, cap, sel, top;
	char field[32];
	struct nf ff;			/* (its editing: nugfield.h) */
	int fdrag;			/* a selection being dragged in it */
	int held;			/* a button held: 1 the action, 2 Cancel, 3 Drive */
	int en0;			/* the action button can be used */
	long long last_click;
	int last_i;
	int ctx;
	void (*k)(int ok, int drive, const char *path, int ctx);
};

static struct win *fd_win;
#define FD ((struct fdlg *)fd_win->data)

static int fd_bx(int i) { return RX; }
static int fd_by(int i) { return i == 0 ? LY + LHT - 20 : i == 1 ? LY + LHT - 54 : LY + 22; }

static const char *fd_dir_name(const char *p)
{
	struct fd_vol *v = &FD->v[FD->vol];
	const char *s;

	if (v->drive < 0) {
		if (!strcmp(p, v->root))
			return v->name;
		s = strrchr(p, '/');
		return s ? s + 1 : p;
	}
	if (p[strlen(p) - 1] == ':')
		return v->name;
	s = strrchr(p, ':');
	return s ? s + 1 : p;
}

static int fd_up(char *p)
{
	struct fd_vol *v = &FD->v[FD->vol];
	char *s;

	if (v->drive < 0) {
		if (!strcmp(p, v->root))
			return 0;
		s = strrchr(p, '/');
		if (s == p)
			s[1] = 0;
		else
			*s = 0;
		if (strlen(p) < strlen(v->root))
			strcpy(p, v->root);
		return 1;
	}
	if (p[strlen(p) - 1] == ':')
		return 0;
	s = strrchr(p, ':');
	if (s == strchr(p, ':'))
		s[1] = 0;
	else
		*s = 0;
	return 1;
}

static void fd_join(char *out, const char *dir, const char *name)
{
	child_of(FD->v[FD->vol].drive < 0 ? 1 : 2, out, dir, name);
}

static void fd_add(const char *name, int dir)
{
	if (strlen(name) > 31)
		return;
	if (FD->n >= FD->cap) {
		void *n = realloc(FD->ents, (FD->cap + 32) * sizeof(*FD->ents));

		if (!n)
			return;
		FD->ents = n;
		FD->cap += 32;
	}
	strcpy(FD->ents[FD->n].name, name);
	FD->ents[FD->n++].dir = dir;
}

static void fd_sort(void)
{
	int i, j;

	for (i = 1; i < FD->n; i++)
		for (j = i; j > 0 && strcasecmp(FD->ents[j - 1].name, FD->ents[j].name) > 0; j--) {
			char t[33];

			memcpy(t, &FD->ents[j], 33);
			memcpy(&FD->ents[j], &FD->ents[j - 1], 33);
			memcpy(&FD->ents[j - 1], t, 33);
		}
}

static void fd_listed(const char *a, int serial)
{
	char k[4], name[40];

	if (!fd_win || FD->serial != serial)
		return;
	if (a[0] == 'e') {
		field(a, 1, k, sizeof(k));
		field(a, 5, name, sizeof(name));
		fd_add(name, k[0] == 'd');
		return;
	}
	FD->loading = 0;
	fd_sort();
	win_redraw(fd_win);
}

static void fd_load(void)
{
	struct fd_vol *v = &FD->v[FD->vol];

	FD->n = 0;
	FD->sel = -1;
	FD->top = 0;
	if (v->drive < 0) {
		DIR *d = opendir(FD->path);
		struct dirent *de;
		char p[300];
		struct stat st;

		if (!d)
			return;
		while ((de = readdir(d))) {
			int dir = de->d_type == DT_DIR;

			if (de->d_name[0] == '.')
				continue;
			if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
				child(p, FD->path, de->d_name);
				dir = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
			}
			fd_add(de->d_name, dir);
		}
		closedir(d);
		fd_sort();
	} else {
		char loc[170] = "@0";

		loc[1] = '0' + v->drive;
		strcpy(loc + 2, FD->path);
		FD->loading = 1;
		hfs_ask(fd_listed, FD->serial, "l", loc, NULL);
	}
}

static void fd_set_vol(int i)
{
	FD->vol = i;
	if (FD->v[i].drive < 0)
		strcpy(FD->path, FD->v[i].root);
	else {
		strcpy(FD->path, FD->v[i].name);
		strcat(FD->path, ":");
	}
	fd_load();
}

static void fd_draw(struct win *w, struct rect r)
{
	struct fdlg *f = w->data;
	int x = w->x, y = w->y, i, rr;
	const char *n = fd_dir_name(f->path);
	static const u16 tri[4] = { 0xFE00, 0x7C00, 0x3800, 0x1000 };
	char l[40];

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	/* the folder box (it pops up the folders it's in) */
	fit(l, n, LW - 40);
	rect(x + LX, y + 8, LW, 20, BLACK);
	fill(x + LX + 2, y + 28, x + LX + LW, y + 29, BLACK);
	fill(x + LX + LW, y + 10, x + LX + LW + 1, y + 29, BLACK);
	blit(x + LX + 6, y + 11, 12, 8, folder_glyph, P_SET);
	text(x + LX + 24, y + 8 + (20 - font_h) / 2, l, BLACK);
	blit(x + LX + LW - 16, y + 16, 7, 4, tri, P_SET);
	/* the list */
	rect(x + LX, y + LY, LW - NE_SBW + 1, LHT, BLACK);
	for (rr = 0; rr < NL; rr++) {
		int ry = y + LY + 1 + rr * LH, sel;

		i = f->top + rr;
		if (i >= f->n)
			continue;
		sel = i == f->sel;
		if (sel)
			fill(x + LX + 1, ry, x + LX + LW - NE_SBW, ry + LH, BLACK);
		if (f->ents[i].dir)
			blit(x + LX + 5, ry + 3, 12, 8, folder_glyph, sel ? P_CLR : P_SET);
		else
			blit(x + LX + 6, ry + 2, 9, 11, doc_glyph, sel ? P_CLR : P_SET);
		fit(l, f->ents[i].name, LW - NE_SBW - 28);
		text(x + LX + 22, ry + (LH - font_h) / 2, l, sel ? WHITE : BLACK);
		if (f->save && !f->ents[i].dir)
			fill(x + LX + 1, ry, x + LX + LW - NE_SBW, ry + LH, DIM);
	}
	draw_vsb(x + LX + LW - NE_SBW, y + LY, LHT,
		 thumb_px(y + LY, LHT, f->top, f->n > NL ? f->n - NL : 0));
	/* the disk's name, the buttons */
	fit(l, f->v[f->vol].name, 96);
	text(x + RX, y + LY, l, BLACK);
	rbutton(x + RX, y + fd_by(0), 96, 20, f->save ? "Save" : "Open", 1, f->held == 1, f->en0);
	rbutton(x + RX, y + fd_by(1), 96, 20, "Cancel", 0, f->held == 2, 1);
	rbutton(x + RX, y + fd_by(2), 96, 20, "Drive", 0, f->held == 3, f->nv > 1);
	if (f->save) {
		int fy = y + LY + LHT + 26, tx = x + LX + 4, ty = fy + (20 - font_h) / 2, tw;
		text(x + LX, fy - font_h - 4, "Save as:", BLACK);
		(void)tw;
		rect(x + LX, fy, LW, 20, BLACK);
		tbox_draw(&f->ff, tx, ty, LW - 10, 1);
	}
}

static void fd_finish(int ok_, const char *path)
{
	struct fdlg *f = FD;
	void (*k)(int, int, const char *, int) = f->k;
	int ctx = f->ctx, drive = f->v[f->vol].drive;
	char p[160];

	if (ok_) {
		last_drive = drive;
		strcpy(last_dir, f->path);
	}
	strncpy(p, path ? path : "", sizeof(p) - 1);
	p[sizeof(p) - 1] = 0;
	win_close(fd_win);
	if (k)
		k(ok_, drive, p, ctx);
}

static void fd_replace(int choice, int ctx)
{
	char p[160];

	if (!fd_win || choice != 0)
		return;
	fd_join(p, FD->path, FD->field);
	fd_finish(1, p);
}

/* Open, Save, or a double-click */
static void fd_act(int from_list)
{
	struct fdlg *f = FD;
	char p[160], msg[100];
	int i;

	if (f->save && (f->sel < 0 || !from_list)) {
		const char *bad = f->v[f->vol].drive < 0 ? "/" : ":";

		if (!f->field[0])
			return;
		msg[0] = 0;
		if (strpbrk(f->field, bad)) {
			cat(msg, sizeof(msg), "A name can't have \"", bad, "\" in it.", (char *)0);
			ne_alert(msg, "OK", NULL, NULL, 0, NULL, 0);
			return;
		}
		if (f->v[f->vol].locked) {
			cat(msg, sizeof(msg), "The disk \"", f->v[f->vol].name, "\" is locked.", (char *)0);
			ne_alert(msg, "OK", NULL, NULL, 0, NULL, 0);
			return;
		}
		for (i = 0; i < f->n; i++)
			if (f->v[f->vol].drive < 0 ? !strcmp(f->ents[i].name, f->field) :
			    !strcasecmp(f->ents[i].name, f->field))
				break;
		if (i < f->n && f->ents[i].dir) {
			ne_alert("There's a folder with that name here.", "OK", NULL, NULL, 0, NULL, 0);
			return;
		}
		if (i < f->n) {
			cat(msg, sizeof(msg), "Replace the file \"", f->field, "\"?", (char *)0);
			ne_alert(msg, "Replace", "Cancel", NULL, 1, fd_replace, 0);
			return;
		}
		fd_join(p, f->path, f->field);
		fd_finish(1, p);
		return;
	}
	if (f->sel < 0 || f->sel >= f->n)
		return;
	if (f->ents[f->sel].dir) {
		fd_join(p, f->path, f->ents[f->sel].name);
		strcpy(f->path, p);
		fd_load();
		if (!f->save)
			f->en0 = 0;
		win_redraw(fd_win);
		return;
	}
	fd_join(p, f->path, f->ents[f->sel].name);
	fd_finish(1, p);
}

static int fd_hit_button(int x, int y)
{
	int i;

	for (i = 0; i < 3; i++)
		if (x >= RX && x < RX + 96 && y >= fd_by(i) && y < fd_by(i) + 20)
			return (i == 0 && !FD->en0) || (i == 2 && FD->nv < 2) ? 0 : i + 1;
	return 0;
}

/* the folder box's menu: the folders it's in */
static int fd_mtitle(struct win *w, int x, int y)
{
	return x >= w->x + LX && x < w->x + LX + LW && y >= w->y + 8 && y < w->y + 28 ? 0 : -1;
}

static void fd_mbuild(struct win *w, int t, int *x, int *y)
{
	char p[160];
	int n = 0;

	strcpy(p, FD->path);
	do
		add_mitem(fd_dir_name(p), A_NONE, n++, 1);
	while (n < 8 && fd_up(p));
	*x = w->x + LX;
	*y = w->y + 28;
}

static void fd_mtitle_draw(struct win *w, int t, int inv) { }

static void fd_mchoose(struct win *w, int t, int item)
{
	if (item <= 0)
		return;
	while (item--)
		fd_up(FD->path);
	fd_load();
	win_redraw(w);
}

static const struct wmenus fd_menus = { fd_mtitle, fd_mbuild, fd_mtitle_draw, fd_mchoose };

static void fd_click(struct win *w, int x, int y, int dbl)
{
	struct fdlg *f = w->data;
	int i;

	if (fd_mtitle(w, w->x + x, w->y + y) == 0) {
		open_menu_at(w, 0);
		menu_tracking = 1;
		return;
	}
	if (x >= LX && x < LX + LW - NE_SBW && y > LY && y < LY + LHT - 1) {
		i = f->top + (y - LY - 1) / LH;
		if (i >= f->n || (f->save && !f->ents[i].dir))
			return;
		dbl = i == f->last_i && now_ms() - f->last_click < 500;
		f->last_click = now_ms();
		f->last_i = i;
		f->sel = i;
		if (!f->save)
			f->en0 = 1;
		win_redraw(w);
		if (dbl)
			fd_act(1);
		return;
	}
	if (x >= LX + LW - NE_SBW && x < LX + LW && y >= LY && y < LY + LHT) {
		int maxtop = f->n > NL ? f->n - NL : 0;

		if (y < LY + NE_SBW)
			f->top--;
		else if (y >= LY + LHT - NE_SBW)
			f->top++;
		else if (y < thumb_px(LY, LHT, f->top, maxtop))
			f->top -= NL - 1;
		else
			f->top += NL - 1;
		if (f->top > maxtop)
			f->top = maxtop;
		if (f->top < 0)
			f->top = 0;
		win_redraw(w);
		return;
	}
	if (f->save && x >= LX && x < LX + LW && y >= LY + LHT + 26 && y < LY + LHT + 46) {
		tbox_down(&f->ff, w->x + LX + 4, w->x + x, w->y + y);	/* (the name: a selection) */
		f->fdrag = 1;
		win_redraw_r(w, R(LX, LY + LHT + 26, LX + LW + 1, LY + LHT + 47));
		return;
	}
	if ((f->held = fd_hit_button(x, y)))
		win_redraw(w);
}

/* (a selection dragged in the name) */
static void fd_tick(struct win *w)
{
	struct fdlg *f = w->data;

	if (!f->fdrag)
		return;
	if (!button)
		f->fdrag = 0;
	else if (nf_drag(&f->ff, tbox_index(&f->ff, mx - w->x - LX - 4)))
		win_redraw_r(w, R(LX, LY + LHT + 26, LX + LW + 1, LY + LHT + 47));
}

static void fd_upf(struct win *w, int x, int y)
{
	struct fdlg *f = w->data;
	int h = f->held;

	f->fdrag = 0;
	if (!h)
		return;
	f->held = 0;
	win_redraw(w);
	if (fd_hit_button(x - w->x, y - w->y) != h)
		return;
	if (h == 1)
		fd_act(0);
	else if (h == 2)
		fd_finish(0, NULL);
	else {
		fd_set_vol((f->vol + 1) % f->nv);
		if (!f->save)
			f->en0 = 0;
		win_redraw(w);
	}
}

static void fd_key(struct win *w, const char *s, int n)
{
	struct fdlg *f = w->data;
	int ch = (u8)s[0], i, k;

	if (n >= 3 && s[0] == 033 && s[1] == '[' && (s[2] == 'A' || s[2] == 'B')) {
		int step = s[2] == 'A' ? -1 : 1;

		k = f->sel;
		do
			k += step;
		while (k >= 0 && k < f->n && f->save && !f->ents[k].dir);
		if (k >= 0 && k < f->n) {
			f->sel = k;
			if (f->sel < f->top)
				f->top = f->sel;
			if (f->sel >= f->top + NL)
				f->top = f->sel - NL + 1;
			if (!f->save)
				f->en0 = 1;
			win_redraw(w);
		}
		return;
	}
	if (f->save && ch != '\r' && ch != '\n' && !(ch == 033 && n == 1)) {
		int l;

		tbox_keys(&f->ff, s, n, NULL);
		l = f->ff.len;
		if (f->en0 != (l > 0)) {	/* (Save's enabled now, or not: it too) */
			f->en0 = l > 0;
			win_redraw_r(w, R(RX - 4, fd_by(0) - 4, RX + 100, fd_by(0) + 24));
		}
		/* (the field only: each key was the whole dialog drawn again) */
		win_redraw_r(w, R(LX, LY + LHT + 26, LX + LW + 1, LY + LHT + 47));
		return;
	}
	if (n != 1)
		return;
	if (ch == '\r' || ch == '\n') {
		if (f->en0)
			fd_act(0);
	} else if (ch == 033)
		fd_finish(0, NULL);
	else if (!f->save && ch > ' ' && ch < 127) {
		for (i = 0; i < f->n && tolower_((u8)f->ents[i].name[0]) < tolower_(ch); i++)
			;
		if (i < f->n) {
			f->sel = i;
			if (f->sel < f->top)
				f->top = f->sel;
			if (f->sel >= f->top + NL)
				f->top = f->sel - NL + 1;
			f->en0 = 1;
			win_redraw(w);
		}
	}
}

static void fd_close(struct win *w)
{
	struct fdlg *f = w->data;

	free(f->ents);
	free(f);
	fd_win = NULL;
}

static const struct win_ops fd_ops = { fd_draw, fd_key, fd_close, fd_click, fd_tick, NULL, fd_upf,
				       NULL, &fd_menus };

static void file_dialog(int save, const char *defname, void (*k)(int, int, const char *, int),
			int ctx)
{
	struct fdlg *f = calloc(1, sizeof(*f));
	struct win *w;
	int i, d;

	if (!f || fd_win) {
		free(f);
		return;
	}
	f->save = save;
	f->k = k;
	f->ctx = ctx;
	f->serial = ++ne_serial;
	f->last_i = -1;
	strcpy(f->v[0].name, "RAM Disk");
	f->v[0].drive = -1;
	f->v[0].root = "/tmp";
	f->nv = 1;
	for (d = 0; d < 2; d++)
		if (dicons[2 + d].state == VS_HFS) {
			strcpy(f->v[f->nv].name, dicons[2 + d].name);
			f->v[f->nv].drive = d;
			f->v[f->nv].locked = dicons[2 + d].locked;
			f->nv++;
		}
#ifdef UNIXHD
	strcpy(f->v[f->nv].name, "Nugget HD");	/* (a disk: saved on too) */
	f->v[f->nv].drive = -1;
	f->v[f->nv].root = "/hd";
	f->v[f->nv].locked = 0;
	f->nv++;
#else
	if (!save) {
		strcpy(f->v[f->nv].name, SYSNM);
		f->v[f->nv].drive = -1;
		f->v[f->nv].root = "/";
		f->v[f->nv].locked = 1;
		f->nv++;
	}
#endif
	if (defname)
		strncpy(f->field, defname, sizeof(f->field) - 1);
	nf_init(&f->ff, f->field, sizeof(f->field));
	f->ff.a = 0;			/* (all of it selected) */
	f->en0 = save && f->field[0];
	w = new_win(RX + 100 + 12, save ? 226 : 186, save ? "Save As" : "Open", &fd_ops);
	if (!w) {
		free(f);
		return;
	}
	w->data = f;
	w->flags = WF_NOMOVE | WF_MODAL;
	fd_win = w;
	/* where the last one was, if that's here */
	f->vol = -1;
	for (i = 0; i < f->nv && f->vol < 0; i++) {
		struct fd_vol *v = &f->v[i];
		int l = strlen(v->name);

		if (v->drive != last_drive)
			continue;
		if (v->drive >= 0) {
			if (!strncmp(last_dir, v->name, l) && last_dir[l] == ':')
				f->vol = i;
		} else if (!strcmp(v->root, "/tmp") || !strcmp(v->root, "/hd")) {
			l = strlen(v->root);
			if (!strncmp(last_dir, v->root, l) && (last_dir[l] == '/' || !last_dir[l]))
				f->vol = i;
		} else
			f->vol = i;
	}
	if (f->vol >= 0) {
		strcpy(f->path, last_dir);
		if (f->v[f->vol].drive < 0 && access(f->path, F_OK))
			fd_set_vol(f->vol);
		else
			fd_load();
	} else
		fd_set_vol(0);
	center(w);
	win_add(w);
}

/* ---- Find ---- */

struct askt {
	char s[64];
	struct nf f;			/* (its editing: nugfield.h) */
	int drag, held, ctx;
	const char *prompt, *ok;
	void (*k)(int ok, const char *s, int ctx);
};

static void ask_draw(struct win *w, struct rect r)
{
	struct askt *a = w->data;
	int fx = w->x + 16, fy = w->y + 34, tx = fx + 4, ty = fy + (20 - font_h) / 2, tw = str_w(a->s);

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	text(w->x + 16, w->y + 12, a->prompt, BLACK);
	rect(fx, fy, w->w - 32, 20, BLACK);
	(void)tw;
	tbox_draw(&a->f, tx, ty, w->w - 40, 1);
	rbutton(w->x + w->w - 16 - 76, w->y + w->h - 32, 76, 20, a->ok, 1, a->held == 1, 1);
	rbutton(w->x + w->w - 16 - 76 - 14 - 76, w->y + w->h - 32, 76, 20, "Cancel", 0, a->held == 2, 1);
}

static void ask_finish(struct win *w, int ok_)
{
	struct askt *a = w->data;
	void (*k)(int, const char *, int) = a->k;
	char s[64];
	int ctx = a->ctx;

	strcpy(s, a->s);
	win_close(w);
	if (k)
		k(ok_, s, ctx);
}

static int ask_hit(struct win *w, int x, int y)
{
	if (y < w->h - 32 || y >= w->h - 12)
		return 0;
	if (x >= w->w - 16 - 76 && x < w->w - 16)
		return 1;
	if (x >= w->w - 16 - 166 && x < w->w - 16 - 90)
		return 2;
	return 0;
}

static void ask_click(struct win *w, int x, int y, int dbl)
{
	struct askt *a = w->data;

	(void)dbl;
	if (x >= 16 && x < w->w - 16 && y >= 34 && y < 54) {	/* (the field: a selection) */
		tbox_down(&a->f, w->x + 20, w->x + x, w->y + y);
		a->drag = 1;
		win_redraw_r(w, R(16, 34, w->w - 16, 55));
		return;
	}
	if ((a->held = ask_hit(w, x, y)))
		win_redraw(w);
}

/* (a selection dragged in the field) */
static void ask_tick(struct win *w)
{
	struct askt *a = w->data;

	if (!a->drag)
		return;
	if (!button)
		a->drag = 0;
	else if (nf_drag(&a->f, tbox_index(&a->f, mx - w->x - 20)))
		win_redraw_r(w, R(16, 34, w->w - 16, 55));
}

static void ask_up(struct win *w, int x, int y)
{
	struct askt *a = w->data;
	int h = a->held;

	a->drag = 0;
	if (!h)
		return;
	a->held = 0;
	if (ask_hit(w, x - w->x, y - w->y) == h)
		ask_finish(w, h == 1 && a->s[0]);
	else
		win_redraw(w);
}

static void ask_key(struct win *w, const char *s, int n)
{
	struct askt *a = w->data;
	int ch = (u8)s[0];

	if (ch == '\r' || ch == '\n')
		ask_finish(w, a->s[0] != 0);
	else if (ch == 033 && n == 1)
		ask_finish(w, 0);
	else {
		tbox_keys(&a->f, s, n, NULL);
		win_redraw_r(w, R(16, 34, w->w - 16, 55));	/* (the field only) */
	}
}

static const struct win_ops ask_ops = { ask_draw, ask_key, plain_close, ask_click, ask_tick, NULL, ask_up };

static void ask_text(const char *title, const char *prompt, const char *okb, const char *s,
		     void (*k)(int, const char *, int), int ctx)
{
	struct askt *a = calloc(1, sizeof(*a));
	struct win *w;

	if (!a)
		return;
	strncpy(a->s, s, sizeof(a->s) - 1);
	nf_init(&a->f, a->s, sizeof(a->s));
	a->f.a = 0;			/* (all of it selected) */
	a->prompt = prompt;
	a->ok = okb;
	a->k = k;
	a->ctx = ctx;
	w = new_win(320, 100, title, &ask_ops);
	if (!w) {
		free(a);
		return;
	}
	w->data = a;
	w->flags = WF_NOMOVE | WF_MODAL;
	center(w);
	win_add(w);
}

/* ---- commands ---- */

static struct win *ne_by_serial(int serial)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops->draw == ne_draw && ((struct ed *)wins[i]->data)->serial == serial)
			return wins[i];
	return NULL;
}

static void save_as_chosen(int ok_, int drive, const char *path, int serial)
{
	struct win *w = ne_by_serial(serial);

	if (!w)
		return;
	ne_use(w);
	if (!ok_) {
		opened(w, 0);
		return;
	}
	save_to(drive, path);
}

static void save_as(void)
{
	file_dialog(1, E->doc_path[0] ? base_name() : "Untitled", save_as_chosen, E->serial);
}

static void save(void)
{
	if (!E->doc_path[0])
		save_as();
	else
		save_to(E->doc_drive, E->doc_path);
}

/* changes not saved: may they go? then k(w, 1), or k(w, 0) if not */
static void may_close_answer(int choice, int serial)
{
	struct win *w = ne_by_serial(serial);

	if (!w)
		return;
	ne_use(w);
	if (choice == 0)
		save();			/* (E->then when it's saved, or not) */
	else
		opened(w, choice == 2);
}

static void may_close(void (*k)(struct win *, int))
{
	char msg[120];

	E->then = k;
	if (!DIRTY) {
		opened(EW, 1);
		return;
	}
	msg[0] = 0;
	cat(msg, sizeof(msg), "Save changes to \"", base_name(), "\" before closing?", (char *)0);
	ne_alert(msg, "Save", "Cancel", "Don't Save", 1, may_close_answer, E->serial);
}

static void new_doc(void)
{
	free(E->buf);
	E->buf = malloc(E->cap = 1024);
	E->g0 = 0;
	E->g1 = E->cap;
	E->text_gen++;
	ed_all_changed();
	E->cur = E->anchor = E->top = 0;
	forget_all();
	E->saved_at = 0;
	E->last_kind = C_NONE;
	E->doc_drive = -1;
	E->doc_path[0] = 0;
	set_title();
	ne_invalidate();
	ne_paint(w_content(EW));
}

static void copy_sel(void)
{
	int fd = open(CLIP, O_WRONLY | O_CREAT | O_TRUNC, 0644), s0 = SEL0, s1 = SEL1, ok_;

	gap_to(s1);
	ok_ = fd >= 0 && write_all(fd, E->buf + s0, s1 - s0) == 0;
	if (fd >= 0 && close(fd) < 0)
		ok_ = 0;
	if (!ok_) {
		unlink(CLIP);
		alert("It couldn't be copied: the RAM disk is full.", "OK", NULL, NULL);
	}
}

static void put_text(const char *s, int n, int kind)
{
	int s0 = SEL0, s1 = SEL1;

	if (kind != C_TYPE || E->last_kind != C_TYPE || s0 != s1)
		E->next_start = 1;
	if (s0 != s1)
		doc_del(s0, s1 - s0, C_NONE);
	E->cur = E->anchor = s0;
	if (doc_ins(s0, s, n, kind))
		E->cur = E->anchor = s0 + n;
	E->last_kind = kind;
}

static void delete_sel(void)
{
	if (E->cur == E->anchor)
		return;
	E->next_start = 1;
	doc_del(SEL0, SEL1 - SEL0, C_NONE);
	E->cur = E->anchor = SEL0;
	E->last_kind = C_NONE;
}

static int find_from(int from)
{
	int n = strlen(E->find_s), len = LEN, i, j;

	for (i = from; i + n <= len; i++) {
		for (j = 0; j < n && tolower_(at(i + j)) == tolower_((u8)E->find_s[j]); j++)
			;
		if (j == n)
			return i;
	}
	return -1;
}

static void find_again(void)
{
	int p;

	if (!E->find_s[0])
		return;
	if ((p = find_from(SEL1)) < 0 && (p = find_from(0)) < 0)
		return;
	E->anchor = p;
	E->cur = p + strlen(E->find_s);
	E->last_kind = C_NONE;
}

static void found(int ok_, const char *s, int serial)
{
	struct win *w = ne_by_serial(serial);

	if (!w || !ok_)
		return;
	ne_use(w);
	strcpy(E->find_s, s);
	find_again();
	ensure_visible();
	ne_refresh();
}

static int clip_size(void)
{
	struct stat st;

	return stat(CLIP, &st) == 0 ? (int)st.st_size : 0;
}

static void then_new(struct win *w, int ok_)
{
	if (ok_)
		new_doc();
}

static void open_chosen(int ok_, int drive, const char *path, int serial)
{
	struct win *w = ne_by_serial(serial);

	if (!w || !ok_)
		return;
	ne_use(w);
	E->then = NULL;
	open_doc(drive, path);
}

static void then_open(struct win *w, int ok_)
{
	if (ok_)
		file_dialog(0, NULL, open_chosen, E->serial);
}

static void then_close(struct win *w, int ok_)
{
	if (ok_) {
		E->saved_at = E->curop;		/* (gone: not asked again) */
		win_close(w);
	}
}

enum { F_NEW, F_OPEN, F_S1, F_SAVE, F_SAVEAS, F_S2, F_CLOSE, F_N };
enum { E_UNDO, E_REDO, E_S1, E_CUT, E_COPY, E_PASTE, E_CLEAR, E_ALL, E_S2, E_FIND, E_AGAIN, E_S3,
       E_LNUMS, E_N };
static const char *const file_items[F_N] = { "New", "Open...", "", "Save", "Save As...", "", "Close" };
static const char file_keys[F_N] = { 'N', 'O', 0, 'S', 0, 0, 'W' };
static const char *const edit_items[E_N] = {
	"Undo", "Redo", "", "Cut", "Copy", "Paste", "Clear", "Select All", "", "Find...", "Find Again",
	"", "Show Line Numbers"
};
static const char edit_keys[E_N] = { 'Z', 'Y', 0, 'X', 'C', 'V', 0, 'A', 0, 'F', 'G', 0, 'L' };

static const struct win_ops ne_ops;
static void ne_resized(struct win *w);

/* Show Line Numbers: kept on Nugget HD (NugPrefs/NugEdit), where it is */
#define NE_PREFS	"/hd/NugPrefs/NugEdit"
static void lnums_load(void)
{
	static int done;
	char b[32];
	int fd, n;

	if (done)
		return;
	done = 1;
	if ((fd = open(NE_PREFS, O_RDONLY)) < 0)
		return;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	b[n > 0 ? n : 0] = 0;
	ne_lnums = strstr(b, "lnums=1") != NULL;
}

static void lnums_set(int on)
{
	int fd, i;

	ne_lnums = on;
	if ((fd = open(NE_PREFS, O_WRONLY | O_CREAT | O_TRUNC, 0644)) >= 0) {
		(void)!write(fd, on ? "lnums=1\n" : "lnums=0\n", 8);
		close(fd);
	}
	for (i = 0; i < nwins; i++)	/* (every document's rows laid out again) */
		if (wins[i]->ops == &ne_ops) {
			ne_resized(wins[i]);
			win_redraw(wins[i]);
		}
}

static void do_cmd(int menu, int item)
{
	if (menu == 0) {
		switch (item) {
		case F_NEW:
			may_close(then_new);
			return;
		case F_OPEN:
			may_close(then_open);
			return;
		case F_SAVE:
			E->then = NULL;
			save();
			return;
		case F_SAVEAS:
			E->then = NULL;
			save_as();
			return;
		case F_CLOSE:
			may_close(then_close);
			return;
		}
		return;
	}
	switch (item) {
	case E_UNDO:
		undo();
		break;
	case E_REDO:
		redo();
		break;
	case E_CUT:
		copy_sel();
		delete_sel();
		break;
	case E_COPY:
		copy_sel();
		break;
	case E_PASTE: {
		int n;
		char *s = slurp_file(CLIP, &n);

		if (s) {
			put_text(s, n, C_NONE);
			free(s);
		} else if (clip_size())
			no_memory();
		break;
	}
	case E_CLEAR:
		delete_sel();
		break;
	case E_ALL:
		E->anchor = 0;
		E->cur = LEN;
		E->last_kind = C_NONE;
		ne_refresh();
		return;
	case E_FIND:
		ask_text("Find", "Find what:", "Find", E->find_s, found, E->serial);
		return;
	case E_AGAIN:
		find_again();
		break;
	case E_LNUMS:
		lnums_set(!ne_lnums);
		ne_use(EW);
		break;
	}
	ensure_visible();
	ne_refresh();
}

/* the strip's menus */
static int ne_mtitle(struct win *w, int x, int y)
{
	int t;

	if (y < w->y || y >= w->y + NE_MB - 1)
		return -1;
	for (t = 0; t < 2; t++)
		if (x >= w->x + ne_title_x(t) && x < w->x + ne_title_x(t) + ne_title_w(t))
			return t;
	return -1;
}

static void ne_mbuild(struct win *w, int t, int *x, int *y)
{
	int i, sel;

	ne_use(w);
	sel = E->cur != E->anchor;
	for (i = 0; i < (t ? E_N : F_N); i++) {
		int en = 1;

		if (t) {
			if (i == E_UNDO)
				en = E->curop > 0;
			else if (i == E_REDO)
				en = E->curop < E->nops;
			else if (i == E_CUT || i == E_COPY || i == E_CLEAR)
				en = sel;
			else if (i == E_PASTE)
				en = clip_size() > 0;
			else if (i == E_ALL)
				en = LEN > 0;
			else if (i == E_AGAIN)
				en = E->find_s[0] != 0;
		}
		add_mitem(t ? edit_items[i] : file_items[i], A_NONE, i, en);
		mitems[menu_n - 1].key = t ? edit_keys[i] : file_keys[i];
		if (t && i == E_LNUMS)
			mitems[menu_n - 1].check = ne_lnums;
	}
	*x = w->x + ne_title_x(t);
	*y = w->y + NE_MB - 1;
}

static void ne_mtitle_draw(struct win *w, int t, int inv)
{
	ne_use(w);
	E->strip_inv = inv ? t : -1;
	ne_paint(R(w->x, w->y, w->x + w->w, w->y + NE_MB - 1));
}

static void ne_mchoose(struct win *w, int t, int item)
{
	ne_use(w);
	do_cmd(t, item);
}

static const struct wmenus ne_menus = { ne_mtitle, ne_mbuild, ne_mtitle_draw, ne_mchoose };

/* ---- keys ---- */

/* the console's Shift (1) and Command (Ctrl: 4) */
static int shift_state(void)
{
	char c = 6;

	return ioctl(0, TIOCLINUX, &c) == 0 ? (u8)c : 0;
}

enum { K_LEFT = 256, K_RIGHT, K_UP, K_DOWN, K_HOME, K_END, K_PGUP, K_PGDN, K_DEL };

static void move_key(int k, int shift, int cmd)
{
	int s0 = SEL0, s1 = SEL1, p = E->cur, L, n, vertical = k == K_UP || k == K_DOWN;

	if (!shift && s0 != s1 && !cmd) {
		p = k == K_LEFT || k == K_UP ? s0 : s1;
		if (!vertical)
			goto done;
	}
	L = line_start_of(p);
	if (vertical && !cmd && E->goal < 0)
		E->goal = col_of(L, p);
	switch (k) {
	case K_LEFT:
		p = cmd ? L : p > 0 ? p - 1 : 0;
		break;
	case K_RIGHT:
		p = cmd ? row_limit(L) : p < LEN ? p + 1 : LEN;
		break;
	case K_UP:
		p = cmd ? 0 : L == 0 ? 0 : pos_at_col(prev_line(L), E->goal);
		break;
	case K_DOWN:
		if (cmd)
			p = LEN;
		else if ((n = after(L)) >= 0 && n > L)
			p = pos_at_col(n, E->goal);
		else
			p = LEN;
		break;
	}
done:
	if (!vertical || cmd)
		E->goal = -1;
	E->cur = p;
	if (!shift)
		E->anchor = p;
	E->last_kind = C_NONE;
}

static void ne_key1(int ch, int shift, int cmd)
{
	char c;
	int i;

	switch (ch) {
	case K_LEFT:
	case K_RIGHT:
	case K_UP:
	case K_DOWN:
		move_key(ch, shift, cmd);
		return;
	case K_HOME:
		move_key(K_UP, shift, 1);
		return;
	case K_END:
		move_key(K_DOWN, shift, 1);
		return;
	case K_PGUP:
	case K_PGDN:
		scroll_rows(ch == K_PGUP ? -(E->rows - 1) : E->rows - 1);
		return;
	}
	E->goal = -1;
	if (ch == 127 || ch == 8 || ch == K_DEL) {
		if (E->cur != E->anchor)
			delete_sel();
		else if (ch == K_DEL) {
			if (E->cur < LEN) {
				if (E->last_kind != C_FWD)
					E->next_start = 1;
				doc_del(E->cur, 1, C_FWD);
				E->last_kind = C_FWD;
			}
		} else if (E->cur > 0) {
			if (E->last_kind != C_BACK)
				E->next_start = 1;
			doc_del(E->cur - 1, 1, C_BACK);
			E->cur = E->anchor = E->cur - 1;
			E->last_kind = C_BACK;
		}
		return;
	}
	if (ch == '\r' || ch == '\n' || ch == '\t' || (ch >= 32 && ch < 256 && ch != 127)) {
		c = ch == '\r' ? '\n' : ch;
		put_text(&c, 1, C_TYPE);
		return;
	}
	if (ch > 0 && ch < 32) {	/* Command-letter */
		c = ch + '@';
		if (c == 'Z' && shift)
			c = 'Y';	/* Shift-Command-Z: Redo */
		for (i = 0; i < F_N; i++)
			if (file_keys[i] == c) {
				do_cmd(0, i);
				return;
			}
		for (i = 0; i < E_N; i++)
			if (edit_keys[i] == c) {
				if ((i == E_CUT || i == E_COPY) && E->cur == E->anchor)
					return;
				do_cmd(1, i);
				return;
			}
	}
}

/* keys from the console: characters, escape sequences for the others */
static void ne_key(struct win *w, const char *s, int n)
{
	int st = shift_state(), shift = st & 1, cmd = (st & 4) != 0, serial;

	ne_use(w);
	serial = E->serial;
	while (n > 0) {
		int ch = (u8)*s, used = 1;

		if (ch == 033 && n >= 3 && s[1] == '[') {
			used = 3;
			switch (s[2]) {
			case 'A': ch = K_UP; break;
			case 'B': ch = K_DOWN; break;
			case 'C': ch = K_RIGHT; break;
			case 'D': ch = K_LEFT; break;
			case 'H': ch = K_HOME; break;
			case 'F': ch = K_END; break;
			default:
				if (s[2] >= '1' && s[2] <= '6' && n >= 4 && s[3] == '~') {
					used = 4;
					ch = s[2] == '1' ? K_HOME : s[2] == '4' ? K_END : s[2] == '5' ? K_PGUP :
					     s[2] == '6' ? K_PGDN : s[2] == '3' ? K_DEL : 0;
				} else
					ch = 0;
			}
		} else if (ch == 033 && n >= 2)
			used = 2, ch = 0;	/* (an Option-key: nothing here) */
		if (ch)
			ne_key1(ch, shift && ch >= 256, cmd && ch >= 256);
		if (!(w = ne_by_serial(serial)))
			return;		/* (closed) */
		ne_use(w);
		s += used;
		n -= used;
	}
	ensure_visible();
	ne_refresh();
}

/* ---- the mouse ---- */

static int pos_at_xy(int x, int y)
{
	int r = y < NE_TY ? 0 : (y - NE_TY) / FH, c = (x + 1 + FW / 2) / FW - 1 - GUT;

	if (r >= E->rows)
		r = E->rows - 1;
	if (E->starts[r] < 0)
		return LEN;
	return pos_at_col(E->starts[r], c < 0 ? 0 : c);
}

static int is_word(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
	       c == '_' || c >= 128;
}

static int word_start(int p)
{
	while (p > 0 && is_word(at(p - 1)))
		p--;
	return p;
}

static int word_end(int p)
{
	while (p < LEN && is_word(at(p)))
		p++;
	return p;
}

static void ne_click(struct win *w, int x, int y, int dbl)
{
	int p, t;

	ne_use(w);
	if (y < NE_MB - 1) {		/* the strip: a menu */
		if ((t = ne_mtitle(w, w->x + x, w->y + y)) >= 0) {
			open_menu_at(w, t);
			menu_tracking = 1;
		}
		return;
	}
	if (x >= E->tw) {		/* the scroll bar: held, it goes on */
		int th0 = NE_MB - 1 + NE_SBW;

		if (E->thumb_drawn < 0 && E->top == 0 && E->starts[E->rows] < 0)
			return;
		if (y < th0)
			E->sb_held = -1;
		else if (y >= w->h - NE_SBW)
			E->sb_held = 1;
		else
			E->sb_held = y < E->thumb_drawn ? -2 : 2;
		scroll_rows(E->sb_held == -1 || E->sb_held == 1 ? E->sb_held : E->sb_held / 2 * (E->rows - 1));
		E->held_at = now_ms() + 350;
		return;
	}
	p = pos_at_xy(x, y);
	if (now_ms() - E->last_click < 450 && p == E->last_pos)
		E->clicks = E->clicks % 3 + 1;
	else
		E->clicks = 1;
	E->last_click = now_ms();
	E->last_pos = p;
	E->goal = -1;
	E->last_kind = C_NONE;
	if (shift_state() & 1)
		E->clicks = 1;
	else
		E->anchor = p;
	E->cur = p;
	E->a0 = E->a1 = p;
	if (E->clicks == 2) {
		E->a0 = word_start(p);
		E->a1 = word_end(p);
		if (E->a0 == E->a1 && p < LEN)
			E->a1 = p + 1;
	} else if (E->clicks == 3) {
		E->a0 = p;
		while (E->a0 > 0 && at(E->a0 - 1) != '\n')
			E->a0--;
		E->a1 = p;
		while (E->a1 < LEN && at(E->a1) != '\n')
			E->a1++;
		if (E->a1 < LEN)
			E->a1++;
	}
	if (E->clicks > 1) {
		E->anchor = E->a0;
		E->cur = E->a1;
	}
	E->sel_drag = 1;
	ne_refresh();
}

/* the button held: the selection follows the pointer (the text scrolls at
 * the window's edges), or the scroll bar goes on */
static void ne_tick(struct win *w)
{
	ne_use(w);
	if (E->sb_held && now_ms() >= E->held_at) {
		if (!button) {
			E->sb_held = 0;
			return;
		}
		scroll_rows(E->sb_held == -1 || E->sb_held == 1 ? E->sb_held : E->sb_held / 2 * (E->rows - 1));
		E->held_at = now_ms() + 80;
	}
	if (E->sel_drag) {
		int x = mx - w->x, y = my - w->y, q;

		if (!button) {
			E->sel_drag = 0;
			return;
		}
		if (y < NE_TY && E->top > 0)
			scroll_rows(-1);
		else if (y >= NE_TY + E->rows * FH && E->starts[E->rows] >= 0)
			scroll_rows(1);
		q = pos_at_xy(x, y);
		if (y < NE_TY && E->top == 0)
			q = 0;
		if (E->clicks == 1)
			E->cur = q;
		else if (q < E->a0) {
			E->anchor = E->a1;
			E->cur = E->clicks == 2 ? word_start(q) : q;
		} else {
			E->anchor = E->a0;
			E->cur = E->clicks == 2 ? word_end(q) : q > E->a1 ? q : E->a1;
		}
		ne_refresh();
		return;
	}
	/* the caret blinks (in front) */
	if (w == front() && E->cur == E->anchor && now_ms() - E->caret_at >= 530 && !w->tile &&
	    !quiet()) {
		layout();
		if (!E->caret_on) {
			E->caret_row = row_of(E->cur);
			E->caret_col = E->caret_row >= 0 ? col_of(E->starts[E->caret_row], E->cur) : -1;
		}
		E->caret_on = !E->caret_on && E->caret_row >= 0;
		E->caret_at = now_ms();
		if (E->caret_row >= 0)
			caret_xor(E->caret_row, E->caret_col);	/* (on or off) */
	} else if (w != front() && E->caret_on) {
		E->caret_on = 0;
		if (E->caret_row >= 0)
			caret_xor(E->caret_row, E->caret_col);
	}
}

static void ne_up(struct win *w, int x, int y)
{
	ne_use(w);
	E->sel_drag = 0;
	E->sb_held = 0;
}

static void lnums_load(void);

static void ne_geometry(struct win *w)
{
	struct ed *e = w->data;

	lnums_load();

	e->tw = w->w - NE_SBW;
	e->cols = e->tw / FW - 2 - GUT;
	if (e->cols > NE_MAXC - 1 - GUT)
		e->cols = NE_MAXC - 1 - GUT;
	if (e->cols < 4)
		e->cols = 4;
	e->rows = (w->h - NE_TY - 2) / FH;
	if (e->rows > NE_MAXR)
		e->rows = NE_MAXR;
	if (e->rows < 1)
		e->rows = 1;
}

static void ne_resized(struct win *w)
{
	ne_use(w);
	ne_geometry(w);
	ne_invalidate();
	E->lay_top = -1;
}

static void ne_close(struct win *w)
{
	struct ed *e = w->data;

	free(e->buf);
	free(e->pool);
	free(e);
}

static const char *const ne_bar[] = { "File", "Edit", NULL };
static const struct win_ops ne_ops = { ne_draw, ne_key, ne_close, ne_click, ne_tick, ne_resized,
				       ne_up, NULL, &ne_menus, .app = "NugEdit", .mnames = ne_bar };

/* a NugEdit: a new document, or the file at path (drive >= 0: a floppy's) */
static void nugedit_open(int drive, const char *path)
{
	struct ed *e = calloc(1, sizeof(*e));
	struct win *w = new_win((64 + 2) * FW + NE_SBW, NE_TY + 20 * FH + 3, "Untitled", &ne_ops);

	if (!e || !w || !(e->buf = malloc(e->cap = 1024))) {
		if (e)
			free(e->buf);
		free(e);
		free(w);
		no_memory();
		return;
	}
	e->g1 = e->cap;
	e->doc_drive = -1;
	e->serial = ++ne_serial;
	e->lay_top = e->shown_top = -1;
	e->thumb_drawn = -2;
	e->goal = -1;
	e->strip_inv = -1;
	e->next_start = 1;
	w->data = e;
	w->flags = WF_GROW | WF_KEYS;	/* (keys in bursts: typed, then drawn once) */
	w->icon = I_COUNT + WMI_NUGEDIT;
	w->minw = 20 * FW + NE_SBW;
	w->minh = NE_TY + 3 * FH + 3;
	ne_geometry(w);
	center_new(w);
	win_add(w);
	ne_use(w);
	if (path)
		open_doc(drive, path);
}

static void nugedit(void)
{
	nugedit_open(-1, NULL);
}

/* Quit Desktop, Restart, Shut Down: each NugEdit with changes asked first
 * (Cancel in one: none of it); then k */
static void (*closing_then)(void);

static void close_next(struct win *w, int ok_);

static void close_editors(void (*k)(void))
{
	int i;

	closing_then = k;
	for (i = nwins - 1; i >= 0; i--)
		if (wins[i]->ops == &ne_ops && ((struct ed *)wins[i]->data)->curop !=
		    ((struct ed *)wins[i]->data)->saved_at) {
			if (wins[i]->tile)
				restore_tile(wins[i]);
			else
				win_raise(wins[i]);
			ne_use(wins[i]);
			may_close(close_next);
			return;
		}
	if (k)
		k();
}

static void close_next(struct win *w, int ok_)
{
	if (!ok_)
		return;			/* (canceled: the desktop stays) */
	E->saved_at = E->curop;
	close_editors(closing_then);
}

/* the desktop's Edit menu: the NugEdit in front's */
static int front_editor(int *sel)
{
	struct win *f = front();

	if (!f || f->ops != &ne_ops)
		return 0;
	ne_use(f);
	*sel = E->cur != E->anchor;
	return 1;
}

static void editor_edit(int copy)
{
	int sel;

	if (front_editor(&sel))
		do_cmd(1, copy ? E_COPY : E_PASTE);
}
static int has_settings(void) { return 1; }
static void settings_open(void) { settings(); }
#else
#ifdef APPDISK
static int pf_has(const char *name);
static void pf_app_open(const char *name);
static int has_settings(void) { return pf_has("Settings"); }
static void settings_open(void) { pf_app_open("Settings"); }
#else
static int has_settings(void) { return 0; }
static void settings_open(void) { }
#endif
static int front_editor(int *sel) { return 0; }
static void editor_edit(int copy) { }
static void close_editors(void (*k)(void)) { k(); }
#endif



#if defined(EDITOR) || defined(PROFILE) || defined(APPDISK)
/* ---- the desktop's pattern, kept on a disk (NugPrefs:Desktop) ---- */

/* the desktop's pattern, now: all of the desktop drawn again */
static void set_desk_pattern(const u8 *p)
{
	memcpy(desk_pat, p, 8);
#ifdef COLOR8
	desk_c8 = 0;
#endif
#ifdef WALLPICS
	free(desk_pic);		/* (a pattern chosen: the picture gone) */
	desk_pic = NULL;
#endif
	desk_only = 1;		/* (the windows haven't changed: around them) */
	repaint(R(0, MBH, SW, SH));
	desk_only = 0;
	glass_redraw();
}

#ifdef COLOR8
/* (a pattern in color, now: px its 64 pixels, bits its 1-bit likeness) */
static void set_desk_pattern8(const u8 *px, const u8 *bits)
{
	set_desk_pattern(bits);		/* (the picture gone too; drawn after) */
	memcpy(desk_pat8, px, 64);
	desk_c8 = 1;
	desk_only = 1;
	repaint(R(0, MBH, SW, SH));
	desk_only = 0;
	glass_redraw();
}
#endif

#ifdef WALLPICS
/* the desktop's picture, now: pic (malloc'd, the screen's size and its
 * name's 32 bytes: the desktop's from now on), called name */
static void set_desk_picture(u8 *pic, const char *name)
{
	if (desk_pic != pic) {
		if (name != PIC_NAME(pic)) {
			strncpy(PIC_NAME(pic), name, 31);
			PIC_NAME(pic)[31] = 0;
		}
		if (DESK_BYTES != PIC_BYTES) {	/* (a bigger screen: the picture in its middle) */
			u8 *d = malloc(DESK_BYTES + 32);
			int y, ox = (SW / 8 - PIC_STRIDE) / 2, oy = (SH - PIC_H) / 2;

			if (!d) {
				free(pic);
				return;
			}
			for (y = 0; y < SH; y++)
				if (y >= oy && y < oy + PIC_H) {
					memset(d + (long)y * STRIDE, desk_pat[y & 7], ox);
					memcpy(d + (long)y * STRIDE + ox, pic + (y - oy) * PIC_STRIDE, PIC_STRIDE);
					memset(d + (long)y * STRIDE + ox + PIC_STRIDE, desk_pat[y & 7],
					       STRIDE - ox - PIC_STRIDE);
				} else
					memset(d + (long)y * STRIDE, desk_pat[y & 7], STRIDE);
			memcpy(DESK_NAME(d), PIC_NAME(pic), 32);
			free(pic);
			pic = d;
		}
		free(desk_pic);
	}
	desk_pic = pic;
	desk_only = 1;
	repaint(R(0, MBH, SW, SH));
	desk_only = 0;
	glass_redraw();
}

/*
 * A MacPaint document's picture (the Unix file f): its top left, the
 * screen's size, into pic. Its format: a 512-byte header, then 720 rows of
 * 72 bytes, each row PackBits'd (n < 128: n + 1 bytes as they are; else the
 * next byte 257 - n times). 0: not one.
 */
static int pntg_bits(const u8 *b, long n, u8 *pic)
{
	const u8 *q = b + 512, *e = b + n;
	u8 row[72 + 128];
	int y;

	for (y = 0; y < PIC_H; y++) {
		int k = 0;

		while (k < 72 && q < e) {
			int c = *q++;

			if (c < 128) {
				if (q + c + 1 > e)
					break;
				memcpy(row + k, q, c + 1);
				k += c + 1, q += c + 1;
			} else if (c > 128) {
				if (q >= e)
					break;
				memset(row + k, *q++, 257 - c);
				k += 257 - c;
			}
		}
		if (k < 72)
			break;
		memcpy(pic + y * PIC_STRIDE, row, PIC_STRIDE);
	}
	return y == PIC_H;
}

static int pntg_read(const char *f, u8 *pic)
{
	int fd = open(f, O_RDONLY), ok_ = 0;
	long n;
	u8 *b;

	if (fd < 0)
		return 0;
	n = lseek(fd, 0, SEEK_END);
	b = n > 512 && n < 262144 ? malloc(n) : NULL;	/* (a bigger screen's version in it too) */
	if (b && lseek(fd, 0, SEEK_SET) == 0 && read(fd, b, n) == n)
		ok_ = pntg_bits(b, n, pic);
	free(b);
	close(fd);
	return ok_;
}

/* (the desktop's picture, by name, from disk d's Wallpapers folder: on it
 * when it's read -- the pattern, if it can't be. pic_pend: its room, its
 * name after it) */
static u8 *pic_pend;

static void desk_pic_read(const char *a, int d)
{
	u8 *pic = pic_pend;

	pic_pend = NULL;
	if (pic && ok(a) && pntg_read(wpt(T_WPDESK), pic) == 1) {
		set_desk_picture(pic, PIC_NAME(pic));
		tl("pic-drawn", 0);
	} else {
		free(pic);
		if (!desk_pic) {
			desk_only = 1;	/* (the pattern, kept in its place) */
			repaint(R(0, MBH, SW, SH));
			desk_only = 0;
		}
	}
	unlink(wpt(T_WPDESK));
}

/*
 * At the start, where the picture is on the disk (hfsd's "p": its runs of
 * 512-byte blocks), then read there straight, into memory -- through hfsd
 * ("c", into a file of ours, then that read), 1.2 s in MAME, and 0.24
 * more to unpack it; this, 0.3 to find it, 0.4 to read its bits as they
 * are (RAW_AT). pic_loc: where it is, for "c" if this can't be.
 */
#define PIC_RUNS	12
static unsigned long *pic_run;	/* [PIC_RUNS][2]: block, count */
static int pic_nrun;
static char *pic_loc;

/* len bytes of the picture's file from off, through its runs, into dst */
static int pic_dev_read(int fd, long off, long len, u8 *dst)
{
	long base = 0;
	int i;

	for (i = 0; i < pic_nrun && len > 0; i++) {
		long rl = (long)pic_run[2 * i + 1] * 512, k;

		if (off < base + rl) {
			k = min(len, base + rl - off);
			if (pread(fd, dst, k, (off_t)pic_run[2 * i] * 512 + off - base) != k)
				return 0;
			dst += k, off += k, len -= k;
		}
		base += rl;
	}
	return len <= 0;
}

static void desk_pic_where(const char *a, int d)
{
	char dev[100], sz[12], m[4];	/* (dev: Nugget HD's, the file's own path) */
	long n = 0;
	int fd = -1, done = 0;
	u8 *b = NULL;
#ifdef SE30
	u8 bh[8], *full = NULL;
#endif

	if (a[0] == 'e') {		/* (a run) */
		char *q;

		if (pic_nrun < PIC_RUNS && pic_run) {
			pic_run[2 * pic_nrun] = strtoul(a + 2, &q, 10);
			pic_run[2 * pic_nrun + 1] = *q ? strtoul(q + 1, NULL, 10) : 0;
		}
		pic_nrun++;
		return;
	}
	if (ok(a) && pic_run && pic_nrun <= PIC_RUNS && pic_pend) {
		n = atoi_(field(a, 3, sz, sizeof(sz)));
		fd = open(field(a, 2, dev, sizeof(dev)), O_RDONLY);
	}
#ifdef SE30
	/* (a bigger screen -- the LC 575's 640 x 480 -- and the picture made
	 * for one too, mkwallpapers.py's "NUGB" before its bits as they are:
	 * that one, the screen's whole (in the middle if it's smaller), not
	 * the Plus's in the pattern) */
	if (fd >= 0 && DESK_BYTES != PIC_BYTES && n > 512 && RAW_AT(n) >= 520 &&
	    pic_dev_read(fd, RAW_AT(n) - 8, 8, bh) && !memcmp(bh + 4, "NUGB", 4)) {
		int w = bh[0] << 8 | bh[1], h = bh[2] << 8 | bh[3], y;
		long at = RAW_AT(n) - 8 - (long)(w / 8) * h;

		if (w % 8 == 0 && w >= 8 && w <= SW && h > 0 && h <= SH && at >= 512 &&
		    (full = malloc(DESK_BYTES + 32))) {
			int ox = (SW - w) / 16, oy = (SH - h) / 2;

			for (y = 0; y < SH; y++)
				memset(full + (long)y * STRIDE, desk_pat[y & 7], STRIDE);
			for (y = 0; y < h; y++)
				if (!pic_dev_read(fd, at + (long)y * (w / 8), w / 8,
						  full + (long)(y + oy) * STRIDE + ox))
					break;
			if (y < h) {
				free(full);
				full = NULL;
			} else {
				memcpy(DESK_NAME(full), PIC_NAME(pic_pend), 32);
				done = 1;
			}
#ifdef COLOR8
			/* (and in color, if it's there: "NUGC" just before, its pixels
			 * a byte each, the palette's -- the 1-bit one round it, made
			 * black and white, where it's smaller) */
			if (full && at >= 520 + 8 && pic_dev_read(fd, at - 8, 8, bh) && !memcmp(bh + 4, "NUGC", 4)) {
				int cw = bh[0] << 8 | bh[1], ch = bh[2] << 8 | bh[3], x;
				long cat = at - 8 - (long)cw * ch;
				u8 *c8 = cw <= SW && ch <= SH && cw > 0 && ch > 0 && cat >= 512 ? malloc((long)SW * SH) : NULL;

				if (c8) {
					int cx = (SW - cw) / 2, cy = (SH - ch) / 2;

					for (y = 0; y < SH; y++)
						for (x = 0; x < SW; x++)
							c8[(long)y * SW + x] = full[(long)y * STRIDE + (x >> 3)] &
									       (0x80 >> (x & 7)) ? C_BLACK : C_WHITE;
					for (y = 0; y < ch; y++)
						if (!pic_dev_read(fd, cat + (long)y * cw, cw, c8 + (long)(y + cy) * SW + cx))
							break;
					if (y < ch) {
						free(c8);
						c8 = NULL;
					}
				}
				free(desk_pic8);
				desk_pic8 = c8;
				desk_pic8_of = c8 ? full : NULL;
			}
#endif
		}
	}
	if (!done)
#endif
	if (fd >= 0 && n > 512 && RAW_AT(n) >= 512 &&	/* (its bits as they are) */
	    pic_dev_read(fd, RAW_AT(n) + PIC_BYTES, 4, (u8 *)m) && !memcmp(m, wpt(T_RAW), 4))
		done = pic_dev_read(fd, RAW_AT(n), PIC_BYTES, pic_pend);
	if (fd >= 0 && !done && n > 512 && n < 262144 && (b = malloc(n)))	/* (unpacked) */
		done = pic_dev_read(fd, 0, n, b) && pntg_bits(b, n, pic_pend);
	if (fd >= 0)
		close(fd);
	free(b);
	free(pic_run);
	pic_run = NULL;
#ifdef SE30
	if (full) {			/* (the screen's own: as it is) */
		free(pic_pend);
		pic_pend = NULL;
		if (desk_pic != full)
			free(desk_pic);
		desk_pic = full;
		desk_only = 1;
		repaint(R(0, MBH, SW, SH));
		desk_only = 0;
		glass_redraw();
	} else
#endif
	if (done) {
		u8 *pic = pic_pend;

		pic_pend = NULL;
		set_desk_picture(pic, PIC_NAME(pic));
		tl("pic-drawn", 0);
	} else if (pic_pend && pic_loc)	/* (as it was: a copy, then read) */
		hfs_ask_next(desk_pic_read, d, "c", pic_loc, wpt(T_WPDESK));
	else
		desk_pic_read(a, d);	/* (the pattern, if it's none) */
	free(pic_loc);
	pic_loc = NULL;
}

static void desk_pic_load(const char *name, int d)
{
	if (pic_pend || !(pic_pend = malloc(PIC_BYTES + 32)) || !(pic_loc = malloc(100))) {
		free(pic_pend);
		pic_pend = NULL;
		return;
	}
	strncpy(PIC_NAME(pic_pend), name, 31);
	PIC_NAME(pic_pend)[31] = 0;
#ifdef UNIXHD
	pic_loc[0] = 0;			/* (Nugget HD's: /hd/Wallpapers) */
	cat(pic_loc, 100, "/hd/Wallpapers/", name, (char *)0);
#else
	pic_loc[0] = '@', pic_loc[1] = '0' + d, pic_loc[2] = 0;
	cat(pic_loc, 100, dicons[2 + d].name, wpt(T_WALLS), name, (char *)0);
#endif
	pic_run = malloc(PIC_RUNS * 2 * sizeof(*pic_run));
	pic_nrun = 0;
	hfs_ask_next(desk_pic_where, d, "p", pic_loc, NULL);	/* (first: it's waited for) */
}
#endif


static void hex8(const u8 *p, char *h)
{
	static const char x[] = "0123456789ABCDEF";
	int i;

	for (i = 0; i < 8; i++) {
		h[2 * i] = x[p[i] >> 4];
		h[2 * i + 1] = x[p[i] & 15];
	}
	h[16] = 0;
}


#ifdef FINDER
#define PREFS_MAX	3000	/* (2600, and a color pattern's 139) */
static int atoi_(const char *s);
static int item_icon(const struct item *it);
/* the rest of NugPrefs:Desktop: Nugget's and the RAM disk's names */
#ifdef SND_PANEL
/*
 * Time zones: the Plus's clock chip keeps local time (as Mac OS's does), so
 * the system's clock is local time too; a zone's for the time server's
 * answer (UTC: sntp.c), and its summer time, by its rule. A zone changed:
 * the clock moved with it, the moment the same.
 */
enum { DST_NONE, DST_US, DST_EU, DST_AU, DST_NZ };
static const struct tzone {
	const char *name;
	short off;			/* (minutes east of UTC, standard time) */
	char dst;
} tzones[] = {
	{ "Hawaii (UTC-10)", -600, DST_NONE },
	{ "Alaska (UTC-9)", -540, DST_US },
	{ "US Pacific (UTC-8)", -480, DST_US },
	{ "US Mountain (UTC-7)", -420, DST_US },
	{ "Arizona (UTC-7)", -420, DST_NONE },
	{ "US Central (UTC-6)", -360, DST_US },
	{ "US Eastern (UTC-5)", -300, DST_US },
	{ "Atlantic (UTC-4)", -240, DST_US },
	{ "Newfoundland (UTC-3:30)", -210, DST_US },
	{ "Brazil (UTC-3)", -180, DST_NONE },
	{ "UTC", 0, DST_NONE },
	{ "UK, Ireland (UTC)", 0, DST_EU },
	{ "Central Europe (UTC+1)", 60, DST_EU },
	{ "Eastern Europe (UTC+2)", 120, DST_EU },
	{ "Moscow (UTC+3)", 180, DST_NONE },
	{ "India (UTC+5:30)", 330, DST_NONE },
	{ "China (UTC+8)", 480, DST_NONE },
	{ "Japan (UTC+9)", 540, DST_NONE },
	{ "Brisbane (UTC+10)", 600, DST_NONE },
	{ "Sydney (UTC+10)", 600, DST_AU },
	{ "New Zealand (UTC+12)", 720, DST_NZ },
};
#define NTZ	((int)(sizeof(tzones) / sizeof(tzones[0])))
#define TZ_UTC	10
static int tz_zone = TZ_UTC;		/* (tzones') */
static int tz_auto;			/* the clock set from a time server, online */
#endif

static void prefs_more(const char *b)
{
	int i;

	{
		const char *p = strstr(b, "nugterm=");

		if (p && p[8] && p[9] && p[10]) {
			nt_bell = p[8] == '1';
			nt_under = p[9] == '1';
			nt_jump = p[10] == '1';
			if (p[11] == '0' || p[11] == '1')	/* (later: the colors, bold) */
				nt_dark = p[11] == '1';
			if (p[11] && (p[12] == '0' || p[12] == '1'))
				nt_bold = p[12] == '1';
			if (p[11] && p[12] && (p[13] == '0' || p[13] == '1'))
				nt_glass = p[13] == '1';
#ifdef COLOR8
			if (p[11] && p[12] && p[13] && p[14] >= 'A' && p[14] <= 'A' + 10)
				nt_see = p[14] - 'A', term_shades();	/* (how see-through) */
			if (p[11] && p[12] && p[13] && p[14] && p[15] >= '0' && p[15] < '0' + NT_FONTS)
				nt_font = p[15] - '0';	/* (its font's size) */
#endif
		}
	}
#ifdef SND_PANEL
	{
		const char *p = strstr(b, "sound=");	/* the volume, the alert sound */

		if (p && p[6] >= '0' && p[6] <= '7' && p[7] >= '0' && p[7] < '0' + NALERT) {
			snd_alert = p[7] - '0';
			snd_set_vol(p[6] - '0');
		}
	}
	{
		const char *p = strstr(b, "timezone=");	/* the zone (its name); set online */
		int z, n;

		for (z = 0; p && z < NTZ; z++) {
			n = strlen(tzones[z].name);
			if (!strncmp(p + 9, tzones[z].name, n) && (p[9 + n] == '\n' || !p[9 + n]))
				tz_zone = z;
		}
		if ((p = strstr(b, "timeauto=")))
			tz_auto = p[9] == '1';
	}
#endif
#ifdef COLOR8
	{
		const char *p = strstr(b, "menubar=");

		if (p && p[8] >= '0' && p[8] <= '2') {
			bar_style = p[8] - '0';
			if (p[9] >= 'A' && p[9] <= 'A' + 10)
				bar_opac = p[9] - 'A';
		}
		if ((p = strstr(b, "titlebars=")) && p[10] >= '0' && p[10] < '0' + TB_N)
			tb_style = p[10] - '0';
		if ((p = strstr(b, "dock=")) && p[5] >= '0' && p[5] <= '2')
			dock_pref = p[5] - '0';
		if ((p = strstr(b, "dockset=")) && p[8] >= '0' && p[8] <= '9' && p[9] >= '0' && p[9] <= '9' &&
		    p[10] >= 'A' && p[10] <= 'K' && (p[11] == '0' || p[11] == '1') &&
		    (p[12] == '0' || p[12] == '1')) {	/* (its size, magnifying, bounce, minimizing) */
			dk_size = (p[8] - '0') * 10 + p[9] - '0';
			dk_size = dk_size < 20 ? 20 : dk_size > 64 ? 64 : dk_size;
			dk_magk = p[10] - 'A';
			dk_bounce_on = p[11] == '1';
			dk_fx = p[12] == '1';
		}
		if ((p = strstr(b, "dockapps="))) {	/* (its apps, in turn: '|' between) */
			p += 9;
			dk_nlist = 0;
			while (*p && *p != '\n' && dk_nlist < DK_LISTN) {
				int n = 0;

				while (p[n] && p[n] != '|' && p[n] != '\n')
					n++;
				if (n > 0 && n < 32) {
					memcpy(dk_list[dk_nlist], p, n);
					dk_list[dk_nlist++][n] = 0;
				}
				p += n;
				if (*p == '|')
					p++;
			}
		}
		if ((p = strstr(b, "drag=")) && (p[5] == '0' || p[5] == '1'))
			live_drag = p[5] - '0';
#ifndef HAVE_METAL8
		if (tb_style == TB_ALUMINUM)
			tb_style = TB_BRUSHED;
#endif
#ifndef HAVE_SILVER8
		if (tb_style == TB_SILVER)
			tb_style = TB_BRUSHED;
#endif
	}
#endif

	for (i = 0; i < 2; i++) {
		char k[8] = "name0=", *p;
		int n = 0;

		k[4] = '0' + i;
		if (!(p = strstr(b, k)))
			continue;
		p += 6;
		while (p[n] && p[n] != '\n' && n < 31)
			n++;
		if (!n)
			continue;
		memcpy(dicons[i].name, p, n);
		dicons[i].name[n] = 0;
		repaint(dicon_rect(i));
	}
	/* "p N X Y": where disk or Trash N is; "s VOL X Y KIND NAME PATH": a
	 * shortcut (tabs between) */
	for (; *b; b += strcspn(b, "\n"), b += *b == '\n') {
		char f[7][100];
		int k, j = 0, v, x, y;

		if ((b[0] != 'p' && b[0] != 's') || b[1] != '\t')
			continue;
		for (k = 0; k < 7; k++) {
			int m = 0;

			while (b[j] && b[j] != '\t' && b[j] != '\n') {
				if (m < 99)
					f[k][m++] = b[j];
				j++;
			}
			f[k][m] = 0;
			if (b[j] == '\t')
				j++;
			else
				break;
		}
		if (k < (b[0] == 'p' ? 3 : 6))
			continue;
		v = atoi_(f[1]);
		x = atoi_(f[2]);
		y = atoi_(f[3]);
		if (b[0] == 'p' && v >= 0 && v < 5) {
			repaint(dicon_rect(v));
			dicons[v].x = x;
			dicons[v].y = y;
			repaint(dicon_rect(v));
		} else if (b[0] == 's') {
			struct item ti;

			for (i = 5; i < NDICONS && dicons[i].state == VS_SHORT; i++)
				;
			if (i == NDICONS)
				continue;
			memset(&dicons[i], 0, sizeof(dicons[i]));
			strncpy(dicons[i].name, f[5], 31);
			strncpy(dicons[i].tpath, f[6], sizeof(dicons[i].tpath) - 1);
			dicons[i].tvol = v;
			dicons[i].tkind = atoi_(f[4]);
			dicons[i].x = x;
			dicons[i].y = y;
			memset(&ti, 0, sizeof(ti));
			strcpy(ti.name, dicons[i].name);
			ti.kind = dicons[i].tkind;
			dicons[i].icon = item_icon(&ti);
			dicons[i].state = VS_SHORT;
			repaint(dicon_rect(i));
		}
	}
}

static int atoi_(const char *s)
{
	int n = 0, neg;

	while (*s == ' ' || *s == '\t')	/* (as atol: /proc/meminfo's) */
		s++;
	neg = *s == '-';
	for (s += neg; *s >= '0' && *s <= '9'; s++)
		n = n * 10 + *s - '0';
	return neg ? -n : n;
}

/* all that's kept, as NugPrefs:Desktop's lines: into b, its length */
static int prefs_text(char *b)
{
	char h[17], *q = b;
	int i;

	hex8(desk_pat, h);
	q = put_str(put_str(q, "pattern="), h);
	*q++ = '\n';
#ifdef COLOR8
	if (desk_c8) {			/* (in color: its 64 pixels, two hex digits each) */
		q = put_str(q, "pattern8=");
		for (i = 0; i < 64; i++) {
			*q++ = "0123456789abcdef"[desk_pat8[i] >> 4];
			*q++ = "0123456789abcdef"[desk_pat8[i] & 15];
		}
		*q++ = '\n';
	}
#endif
#ifdef WALLPICS
	/* (the picture over it: its name -- none, a pattern chosen: no line
	 * at all is the first picture's, T_DEFAULT) */
	q = put_str(put_str(put_str(q, wpt(T_PICEQ)), desk_pic_name), "\n");
#endif
	q = put_str(q, "nugterm=");	/* NugTerm's: beep, underline, to the bottom */
	*q++ = '0' + nt_bell;
	*q++ = '0' + nt_under;
	*q++ = '0' + nt_jump;
	*q++ = '0' + nt_dark;
	*q++ = '0' + nt_bold;
	*q++ = '0' + nt_glass;
#ifdef COLOR8
	*q++ = 'A' + nt_see;
	*q++ = '0' + nt_font;
#endif
	*q++ = '\n';
#ifdef SND_PANEL
	q = put_str(q, "sound=");	/* the volume, the alert sound */
	*q++ = '0' + snd_vol;
	*q++ = '0' + snd_alert;
	*q++ = '\n';
	q = put_str(put_str(q, "timezone="), tzones[tz_zone].name);	/* the time zone; */
	q = put_str(q, tz_auto ? "\ntimeauto=1\n" : "\ntimeauto=0\n");	/* set online */
#endif
#ifdef COLOR8
	q = put_str(q, "menubar=");	/* the menu bar's look, how opaque */
	*q++ = '0' + bar_style;
	*q++ = 'A' + bar_opac;
	*q++ = '\n';
	q = put_str(q, "titlebars=");	/* the title bars' face */
	*q++ = '0' + tb_style;
	*q++ = '\n';
	q = put_str(q, "dock=");	/* the Dock: with OS-EX, always, never */
	*q++ = '0' + dock_pref;
	*q++ = '\n';
	q = put_str(q, "dockset=");	/* its size, magnifying, bounce, minimizing */
	*q++ = '0' + dk_size / 10;
	*q++ = '0' + dk_size % 10;
	*q++ = 'A' + dk_magk;
	*q++ = '0' + dk_bounce_on;
	*q++ = '0' + dk_fx;
	*q++ = '\n';
	if (dk_nlist >= 0) {		/* its apps (none set: dk_favs) */
		int k;

		q = put_str(q, "dockapps=");
		for (k = 0; k < dk_nlist; k++)
			q = put_str(put_str(q, k ? "|" : ""), dk_list[k]);
		*q++ = '\n';
	}
	q = put_str(q, "drag=");	/* windows dragged: 0 an outline, 1 live */
	*q++ = '0' + live_drag;
	*q++ = '\n';
#endif
	for (i = 0; i < 2; i++) {
		char k[8] = "name0=";

		k[4] = '0' + i;
		q = put_str(put_str(q, k), dicons[i].name);
		*q++ = '\n';
	}
	for (i = 0; i < NDICONS; i++) {	/* where each is; the shortcuts */
		if (i >= 5 && dicons[i].state != VS_SHORT)
			continue;
		q = put_str(q, i < 5 ? "p\t" : "s\t");
		q = put_num(q, i < 5 ? i : dicons[i].tvol, 0);
		*q++ = '\t';
		q = put_num(q, dix(i), 0);
		*q++ = '\t';
		q = put_num(q, diy(i), 0);
		if (i >= 5) {
			*q++ = '\t';
			q = put_num(q, dicons[i].tkind, 0);
			q = put_str(put_str(put_str(put_str(q, "\t"), dicons[i].name), "\t"),
				    dicons[i].tpath);
		}
		*q++ = '\n';
	}
	return q - b;
}

static void prefs_saved(const char *a, int d) { }

/* what's kept, onto the ProFile (if it's there, and can be written) */
static void prefs_save(void)
{
	char loc[80] = "@0", *b;
	int fd, n;

#ifdef UNIXHD
	if (!(b = malloc(PREFS_MAX)))	/* (Nugget HD's NugPrefs: always there) */
		return;
#else
	if (dicons[pf_vol].state != VS_HFS || dicons[pf_vol].locked || !(b = malloc(PREFS_MAX)))
		return;
#endif
	n = prefs_text(b);
	fd = open("/tmp/.prefsave", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || write(fd, b, n) != n) {
		if (fd >= 0)
			close(fd);
		free(b);
		return;
	}
	close(fd);
	free(b);
#ifdef UNIXHD
	strcpy(loc, "/hd/NugPrefs");
#else
	pf_at(loc);
	cat(loc, sizeof(loc), dicons[pf_vol].name, ":NugPrefs", (char *)0);
#endif
	hfs_ask(NULL, 0, "k", loc, NULL);
#ifdef UNIXHD
	strcat(loc, "/Desktop");
#else
	strcat(loc, ":Desktop");
#endif
	hfs_ask(NULL, 0, "x", loc, NULL);
	hfs_ask(prefs_saved, 0, "c", "/tmp/.prefsave", loc);
}
#else
#define PREFS_MAX	64
#endif

/* a Mac disk put in: its NugPrefs:Desktop's pattern on the desktop */
static void prefs_read(const char *a, int d)
{
	char *b, *p;
	int fd, n = 0, i;
	u8 pat[8];
#ifdef WALLPICS
	char nm[32];
	const char *want = wpt(T_DEFAULT);
#endif

	if (!ok(a) || !(b = malloc(PREFS_MAX))) {	/* (not kept: a moment's) */
#ifdef WALLPICS
		if (!ok(a) && !desk_pic)	/* (none kept: the first picture, if it's there) */
			desk_pic_load(wpt(T_DEFAULT), d);
#endif
		return;
	}
	fd = open("/tmp/.prefs", O_RDONLY);
	if (fd >= 0) {
		n = read(fd, b, PREFS_MAX - 1);
		close(fd);
	}
	unlink("/tmp/.prefs");
	b[n > 0 ? n : 0] = 0;
#ifdef FINDER
	prefs_more(b);
#endif
#ifdef WALLPICS
	/* (the picture it says -- "" none; no line, the first picture) */
	if ((p = strstr(b, wpt(T_PICEQ)))) {
		p += 8;
		for (i = 0; i < 31 && p[i] && p[i] != '\n'; i++)
			nm[i] = p[i];
		nm[i] = 0;
		want = nm;
	}
#endif
	if ((p = strstr(b, "pattern="))) {
		p += 8;
		for (i = 0; i < 8; i++) {
			int hi = hexnum_c(p[2 * i]), lo = hexnum_c(p[2 * i + 1]);

			if (hi < 0 || lo < 0)
				break;
			pat[i] = hi << 4 | lo;
		}
#ifdef WALLPICS
		/* (a picture too: the pattern kept under it, not drawn -- the
		 * picture's drawn once, when it's read) */
		if (i == 8 && *want) {
			memcpy(desk_pat, pat, 8);
			i = 0;
		}
#endif
		if (i == 8)
			set_desk_pattern(pat);
	}
#ifdef COLOR8
	if ((p = strstr(b, "pattern8="))) {	/* (the pattern in color) */
		u8 px[64];

		p += 9;
		for (i = 0; i < 64; i++) {
			int hi = hexnum_c(p[2 * i]), lo = hexnum_c(p[2 * i + 1]);

			if (hi < 0 || lo < 0)
				break;
			px[i] = hi << 4 | lo;
		}
		if (i == 64) {
#ifdef WALLPICS
			if (*want) {	/* (under the picture: kept, not drawn) */
				memcpy(desk_pat8, px, 64);
				desk_c8 = 1;
			} else
#endif
				set_desk_pattern8(px, desk_pat);
		}
	}
#endif
#ifdef WALLPICS
	if (*want && strcmp(want, desk_pic_name))
		desk_pic_load(want, d);
#endif
	free(b);
}


static void prefs_look(int d)
{
	char loc[80] = "@0";

	loc[1] = '0' + d;
	cat(loc, sizeof(loc), dicons[2 + d].name, ":NugPrefs:Desktop", (char *)0);
	unlink("/tmp/.prefs");
	hfs_ask(prefs_read, d, "c", loc, "/tmp/.prefs");
}


#ifdef APPDISK
/*
 * The Lisa: an app's pattern (Wallpaper's, NP_DESKPAT), on the desktop and
 * kept on the ProFile as NugPrefs:Desktop, read again whenever the desktop
 * starts (mounted). The app's told how it went (NE_DONE: 1 saved).
 */
struct appc;
static void app_done(struct appc *c, int okay);
static struct appc *pat_app;

static void pat_saved(const char *a, int d)
{
	unlink("/tmp/.wallpaper");
	app_done(pat_app, ok(a));
	pat_app = NULL;
}

static void desk_save(struct appc *c, const u8 *pat)
{
	char loc[80] = "@0", h[17], line[32], *b = line;
	int fd, n;

	set_desk_pattern(pat);
	if (dicons[pf_vol].state != VS_HFS || dicons[pf_vol].locked || pat_app) {
		app_done(c, 0);
		return;
	}
#ifdef FINDER
	if (!(b = malloc(PREFS_MAX))) {	/* (the pattern's set: kept with the rest) */
		app_done(c, 0);
		return;
	}
	n = prefs_text(b);
	(void)h;
#else
	hex8(pat, h);
	n = put_str(put_str(line, "pattern="), h) - line;
	line[n++] = '\n';
#endif
	fd = open("/tmp/.wallpaper", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	n = fd >= 0 && write(fd, b, n) == n;
	if (fd >= 0)
		close(fd);
	if (b != line)
		free(b);
	if (!n) {
		app_done(c, 0);
		return;
	}
	pat_app = c;
	/* (in order: the folder, made if it isn't there; the old one out; the new in) */
	pf_at(loc);
	cat(loc, sizeof(loc), dicons[pf_vol].name, ":NugPrefs", (char *)0);
	hfs_ask(NULL, 0, "k", loc, NULL);
	strcat(loc, ":Desktop");
	hfs_ask(NULL, 0, "x", loc, NULL);
	hfs_ask(pat_saved, 0, "c", "/tmp/.wallpaper", loc);
}
#endif
#endif

#ifdef EDITOR
#ifdef CPU_MENU
/*
 * The Display settings' block (stage 2's, on the boot volume -- Settings'
 * Display page, and the black-and-white desktop's Use 256 Colors): where
 * it is, what's in it, kept.
 */
#define DP_MONO		2	/* (stage2.c's DP_ flags) */
#define DP_GAMMA	4	/* (the card's gamma kept: off by default) */
#define DPB_W	110

static char fb_id[20];		/* (the frame buffer's driver's name for it: main's) */
static struct win *dp_win;
static struct {
	int ok, cur, want, color, held;
	long off;
	char dev[16];
	char msg[80];
} DP;

static void restart_ok(int yes);

/* (a hex value on the kernel's command line, after key: -1 none) */
static long dp_arg(const char *key)
{
	char *c = slurp("/proc/cmdline"), *p = c ? strstr(c, key) : NULL;

	long v = 0;

	if (!p)
		return -1;
	for (p += strlen(key); ; p++) {	/* (hex: strtol brought the C library's parser) */
		int d = *p >= '0' && *p <= '9' ? *p - '0' : (*p | 32) >= 'a' && (*p | 32) <= 'f' ? (*p | 32) - 'a' + 10 : -1;

		if (d < 0)
			break;
		v = v * 16 + d;
	}
	return v;
}

/* the boot volume's partition: the one with stage 2 at off - 0xFE00 */
static int dp_open(void)
{
	char m[16];
	int i, fd;

	if (DP.off < 0xFE00)
		return -1;
	for (i = 0; i < 8; i++) {
		strcpy(DP.dev, "/dev/sda3");
		DP.dev[7] = 'a' + i;
		if ((fd = open(DP.dev, O_RDWR)) < 0)
			continue;
		if (pread(fd, m, 16, DP.off - 0xFE00) == 16 && !memcmp(m, "NuggetMac030Boot", 16))
			return fd;
		close(fd);
	}
	return -1;
}

static void dp_load(void)
{
	unsigned char b[16];
	int fd;

	DP.off = dp_arg("nugget.prefs=");
	DP.cur = dp_arg("nugget.disp=");
	if (DP.cur < 0)
		DP.cur = 0;
	DP.color = dp_arg("nugget.color=") == 1;
	DP.want = DP.cur;
	DP.ok = 0;
	if ((fd = dp_open()) < 0)
		return;
	DP.ok = 1;
	if (pread(fd, b, 16, DP.off) == 16)
		DP.want = !memcmp(b, "NugPrefs", 8) && b[8] == 1 ? b[9] : 0;
	close(fd);
}

static void dp_save(void)
{
	unsigned char b[512];
	int fd = dp_open();

	memset(b, 0, sizeof(b));
	memcpy(b, "NugPrefs", 8);
	b[8] = 1;
	b[9] = DP.want & ~1;	/* (bit 0, once "gamma off": gone) */
	if (fd < 0 || pwrite(fd, b, 512, DP.off) != 512 || fsync(fd)) {
		strcpy(DP.msg, "The setting couldn't be kept on the startup disk.");
		if (fd >= 0)
			close(fd);
		return;
	}
	close(fd);
	DP.msg[0] = 0;
}

static int dp_mono_ok(void) { return DP.ok && DP.color && !CPU_PPC; }

/* (the flags that do something here: what Restart Now's for) */
static int dp_changed(void)
{
	int mask = DP_GAMMA | (dp_mono_ok() ? DP_MONO : 0);

	return DP.ok && ((DP.want ^ DP.cur) & mask);
}


#ifndef COLOR8
/* (the black-and-white desktop, on a screen with 256 colors to be had, by
 * Display's choice: Settings' Use 256 Colors, the way back) */
static int st_mono_back(void)
{
	static int k = -1;

	if (k < 0) {
		long c = dp_arg("nugget.color="), d = dp_arg("nugget.disp=");

		k = c == 1 && d >= 0 && (d & DP_MONO);
	}
	return k;
}
#define ROW7	(cpu_menu_on() ? 238 : 210)	/* (its row) */
#endif
#endif

/* ---- Settings: the date and time (desktop/settings.c's) ---- */

/*
 * The date and time follow the clock until one of their parts is changed:
 * click a part (it's inverted), then the arrows beside them, the Up and
 * Down keys, or digits; Tab (or Left, Right) goes from part to part. Set
 * Clock sets the system time and the Plus's clock chip (the kernel's
 * /proc/macplus_rtc). Double-click the date or the time and it can be
 * typed instead ("11/28/2026", "10:29 PM" or "22:29"). Like Mac OS, the
 * chip keeps local time, and so does Nugget Linux. The network set's: a
 * time zone (a click, the next: the clock moved with it), and the clock set
 * from a time server while online (sntp, its UTC, made the zone's time).
 */
#define ST_W	340
#ifdef SND_PANEL
#ifdef CPU_MENU
#ifdef COLOR8			/* (and the processor's row; in color the menu bar's) */
#ifdef SETWIN			/* (the Settings window's: no menu bar's row) */
#define ST_H	(250 + (cpu_menu_on() ? 28 : 0))
#else
#define ST_H	(250 + (cpu_menu_on() ? 28 : 0) + 28)
#endif
#define ROW6	(210 + (cpu_menu_on() ? 28 : 0))	/* the menu bar's look */
static void menubar_win(void);
#else
#define ST_H	((cpu_menu_on() ? 278 : 250) + (st_mono_back() ? 28 : 0))
#endif
#define ROW5	210		/* the processor */
#define CPB_W	128		/* its button */
#define CPB_X	(ST_W - 12 - CPB_W)
#else
#define ST_H	250		/* (and the time zone's, the sound's rows) */
#endif
#define ROWZ	68		/* the time zone */
#define ROWA	94		/* set from the Internet */
#define MSG_Y	118		/* (what happened) */
#define ROW3	152		/* the volume */
#define ROW4	180		/* the alert sound */
#define ZW	190		/* the zone's box */
/* the zones' list, dropped under it: ZL_N shown, a scroll bar at its right */
#define ZL_N	6
#define ZL_RH	(font_h + 4)
#define ZL_X	(PX - 4)
#define ZL_Y	(ROWZ + font_h + 3)
#define ZL_H	(ZL_N * ZL_RH + 2)
#define ZL_SB	16
#define SX	84		/* the sound rows' controls (past "Volume:") */
#define VX	(SX + 40)	/* the volume's bars */
#define AW	110		/* the alert sound's box */
/* the alert sounds' list: popped up over the rows above it (the panel's
 * last row: no room under it), each sound a row */
#define AL_RH	(font_h + 4)
#define AL_H	(NALERT * AL_RH + 2)
#define AL_X	(SX - 2)
#define AL_Y	(ROW4 - 3 - AL_H)
#else
#define ST_H	140
#define MSG_Y	74
#endif
#define ROW1	16
#define ROW2	42
#define PX	66
#define AX	(ST_W - 34)
#define SBTN_W	96
#define SBTN_H	20
#define SBTN_Y	(ST_H - 30)

enum { P_MON, P_DAY, P_YEAR, P_HOUR, P_MIN, P_AMPM, NP };
enum { B_NET, B_WALL, B_SET, NB, B_UP = NB, B_DOWN, B_CPU, B_BAR0, B_COLOR = B_BAR0 + 3 };	/* (B_BAR0-2: the menu bar's) */
#ifdef SETWIN	/* (the Settings window's General: Network's and Appearance's
		 * in its list -- no buttons for them here) */
#define ST_NONET	1
static const int st_bx[NB] = { 12, 12, ST_W - 12 - SBTN_W };
#else
#define ST_NONET	0
static const int st_bx[NB] = { 12, 12 + SBTN_W + 10, ST_W - 12 - SBTN_W };
#endif
static const char *const st_blab[NB] = { "Network...", "Wallpaper...", "Set Clock" };
static const int mdays[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

struct date { int year, mon, mday, hour, min; };	/* mon 0-11 */

struct settings {
	struct date t;			/* what's shown */
	int sel, edited, held, typed, editing;	/* editing: 1 the date, 2 the time */
	char ebuf[20], msg[64];
	int px[NP], pw[NP];
	long long at, last_click;
	int last_row;
	int zopen, ztop, zsel;		/* (the zones' list: open, its first shown, the lit one) */
	int aopen, asel;		/* (the alert sounds' list: open, the lit one) */
};

static struct win *st_win;

/* the date and time of the seconds since 1970 (days to the civil date) */
static void date_of(long s, struct date *d)
{
	long z = s / 86400 + 719468, era, doe, yoe, doy, mp;

	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = z - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d->mday = doy - (153 * mp + 2) / 5 + 1;
	d->mon = mp < 10 ? mp + 2 : mp - 10;
	d->year = yoe + era * 400 + (d->mon <= 1);
	d->hour = s % 86400 / 3600;
	d->min = s % 3600 / 60;
}

static long secs_of(const struct date *c)
{
	long y = c->year, m = c->mon + 1, era, yoe, doy, doe;

	y -= m <= 2;
	era = y / 400;
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + c->mday - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return ((era * 146097 + doe - 719468) * 24 + c->hour) * 3600L + c->min * 60L;
}

#ifdef SND_PANEL
/* a month's day: the n-th Sunday (n < 0: the last); mon 0-11 */
static int sunday(int y, int mon, int n)
{
	struct date d = { y, mon, 1, 0, 0 };
	int dow, last;

	if (n > 0) {
		dow = (int)((secs_of(&d) / 86400 + 4) % 7);	/* (1970's first: a Thursday) */
		return 1 + (7 - dow) % 7 + 7 * (n - 1);
	}
	last = mdays[mon] - (mon == 1 && (y % 4 || (y % 100 == 0 && y % 400)));
	d.mday = last;
	dow = (int)((secs_of(&d) / 86400 + 4) % 7);
	return last - dow;
}

/* seconds since 1970 of a day's hour, as UTC */
static long tz_at(int y, int mon, int mday, int hour)
{
	struct date d = { y, mon, mday, hour, 0 };

	return secs_of(&d);
}

/* the zone's offset from UTC (seconds) at the moment utc: its summer
 * time's, when it's on (by the zone's rule, as it now stands) */
static long zone_off(long utc)
{
	const struct tzone *z = &tzones[tz_zone];
	long std = z->off * 60L, a, b;
	struct date d;
	int on = 0;

	if (z->dst == DST_NONE)
		return std;
	date_of(utc + std, &d);
	switch (z->dst) {
	case DST_US:	/* the second Sunday of March, 2 AM; the first of November */
		a = tz_at(d.year, 2, sunday(d.year, 2, 2), 2) - std;
		b = tz_at(d.year, 10, sunday(d.year, 10, 1), 2) - std - 3600;
		on = utc >= a && utc < b;
		break;
	case DST_EU:	/* the last Sundays of March and October, 1 AM UTC */
		a = tz_at(d.year, 2, sunday(d.year, 2, -1), 1);
		b = tz_at(d.year, 9, sunday(d.year, 9, -1), 1);
		on = utc >= a && utc < b;
		break;
	case DST_AU:	/* from the first Sunday of October to April's */
		a = tz_at(d.year, 9, sunday(d.year, 9, 1), 2) - std;
		b = tz_at(d.year, 3, sunday(d.year, 3, 1), 3) - std - 3600;
		on = utc >= a || utc < b;
		break;
	default:	/* New Zealand: the last Sunday of September to April's first */
		a = tz_at(d.year, 8, sunday(d.year, 8, -1), 2) - std;
		b = tz_at(d.year, 3, sunday(d.year, 3, 1), 3) - std - 3600;
		on = utc >= a || utc < b;
	}
	return std + (on ? 3600 : 0);
}

/* now, UTC (the clock's local, less the zone's offset) */
static long utc_now(void)
{
	long l = time(NULL);

	return l - zone_off(l - tzones[tz_zone].off * 60L);
}

/* the clock (the system's and the chip's: local time) set to t */
static int set_local(long t)
{
	char b[16], *p = put_num(b, t, 0);
	int fd = open("/proc/macplus_rtc", O_WRONLY), r;

	*p++ = '\n';
	r = fd >= 0 && write(fd, b, p - b) == p - b;
	if (fd >= 0)
		close(fd);
#ifdef MMUMAC
	if (fd < 0) {		/* (no Plus kernel's: the system's time, and the
				 * chip's through the RTC class's /dev/rtc0) */
		struct timeval tv = { t, 0 };
		struct tm g;
		struct rtc_time rt;

		r = settimeofday(&tv, NULL) == 0;
		if (r && gmtime_r(&tv.tv_sec, &g) && (fd = open("/dev/rtc0", O_WRONLY)) >= 0) {
			memset(&rt, 0, sizeof(rt));
			rt.tm_sec = g.tm_sec, rt.tm_min = g.tm_min, rt.tm_hour = g.tm_hour;
			rt.tm_mday = g.tm_mday, rt.tm_mon = g.tm_mon, rt.tm_year = g.tm_year;
			ioctl(fd, RTC_SET_TIME, &rt);
			close(fd);
		}
	}
#endif
	clock_text[0] = 0;		/* (the menu bar's, again) */
	return r;
}

/* ---- the time from a time server (sntp, a helper: it waits, not us) ---- */

static pid_t sntp_pid;
static int sntp_fd = -1, sntp_n;
static char sntp_buf[24];
static long long sntp_next;		/* (when to ask again: loop_ms) */

static void st_said(const char *m);

static void sntp_read(void)
{
	/* (st 0 unless waitpid says otherwise: the main loop's waitpid(-1) may
	 * have reaped sntp first -- it prints only a time it got, checked below) */
	int n = read(sntp_fd, sntp_buf + sntp_n, sizeof(sntp_buf) - 1 - sntp_n), st = 0;
	long u = 0;
	const char *p;

	if (n > 0) {
		sntp_n += n;
		if (sntp_n < (int)sizeof(sntp_buf) - 1)
			return;
	}
	fd_unwatch(sntp_fd);
	close(sntp_fd);
	sntp_fd = -1;
	if (sntp_pid > 0 && waitpid(sntp_pid, &st, 0) != sntp_pid)
		st = 0;
	sntp_buf[sntp_n] = 0;
	for (p = sntp_buf; *p >= '0' && *p <= '9'; p++)
		u = u * 10 + *p - '0';
	if (st == 0 && u > 1700000000L && set_local(u + zone_off(u))) {
		sntp_next = loop_ms + 6 * 3600 * 1000LL;	/* (again in six hours) */
		st_said("The clock is set from the Internet.");
	} else {
		sntp_next = loop_ms + 10 * 60 * 1000LL;		/* (in ten minutes) */
		st_said("No time server answered.");
	}
}

/* the time asked for (online, sntp there, not asking already) */
static void sntp_start(void)
{
	int pout[2];

	if (sntp_fd >= 0 || !net_up() || access("/bin/sntp", X_OK) || pipe(pout))
		return;
	sntp_pid = vfork();
	if (sntp_pid == 0) {
		int nul = open("/dev/null", O_RDWR);

		dup2(nul, 0);
		dup2(pout[1], 1);
		dup2(nul, 2);
		execl("/bin/sntp", "sntp", (char *)0);
		_exit(127);
	}
	close(pout[1]);
	if (sntp_pid < 0) {
		close(pout[0]);
		return;
	}
	sntp_fd = pout[0];
	sntp_n = 0;
	fcntl(sntp_fd, F_SETFD, FD_CLOEXEC);
	fd_watch(sntp_fd, sntp_read);
	sntp_next = loop_ms + 10 * 60 * 1000LL;
	st_said("Asking a time server...");
}

/* (each 2 s, tray_check's: online and set to, when it's time) */
static void sntp_check(int online)
{
	if (online && tz_auto && sntp_fd < 0 && loop_ms >= sntp_next)
		sntp_start();
}

/* the zone changed: the clock moved with it (the moment the same) */
static void tz_set(int z)
{
	long u = utc_now();

	tz_zone = z;
	set_local(u + zone_off(u));	/* (no time server asked: the moment's known) */
}
#endif

static void st_part(struct settings *s, int i, char *o)
{
	int h = s->t.hour % 12;

	switch (i) {
	case P_MON: put_num(o, s->t.mon + 1, 0); break;
	case P_DAY: put_num(o, s->t.mday, 0); break;
	case P_YEAR: put_num(o, s->t.year, 0); break;
	case P_HOUR: put_num(o, h ? h : 12, 0); break;
	case P_MIN: o[0] = '0' + s->t.min / 10; o[1] = '0' + s->t.min % 10; o[2] = 0; break;
	default: strcpy(o, s->t.hour < 12 ? "AM" : "PM");
	}
}

static void st_row(struct win *w, int y, int first, int last, const char *sep)
{
	struct settings *s = w->data;
	char p[8];
	int x = PX, i;

	for (i = first; i <= last; i++) {
		st_part(s, i, p);
		s->px[i] = x - 2;
		s->pw[i] = str_w(p) + 4;
		if (i == s->sel)
			fill(w->x + s->px[i], w->y + y - 1, w->x + s->px[i] + s->pw[i], w->y + y - 1 + font_h + 2, BLACK);
		text(w->x + x, w->y + y, p, i == s->sel ? WHITE : BLACK);
		x += str_w(p) + 2;
		if (i < last) {
			const char *q = i == P_MIN ? " " : sep;

			text(w->x + x + 2, w->y + y, q, BLACK);
			x += str_w(q) + 6;
		}
	}
}

static void st_draw(struct win *w, struct rect r)
{
	struct settings *s = w->data;
	int i, up, x0 = w->x, y0 = w->y;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
#if defined(CPU_MENU) && defined(COLOR8)
	{	/* (its groups parted: the date and time; the sound; the system) */
		int sy[3] = { (MSG_Y + font_h + ROW3) / 2, (ROW4 + font_h + ROW5) / 2 - 4, SBTN_Y - 12 }, k;

		for (k = 0; k < 3; k++)
			fill_c(x0 + 12, y0 + sy[k], x0 + ST_W - 12, y0 + sy[k] + 1, C_LITE);
	}
#endif
	text(x0 + 12, y0 + ROW1, "Date:", BLACK);
	text(x0 + 12, y0 + ROW2, "Time:", BLACK);
	for (i = 1; i <= 2; i++) {
		int y = i == 1 ? ROW1 : ROW2;

		if (s->editing == i) {		/* typed into, as a field */
			rect(x0 + PX - 4, y0 + y - 3, AX - PX - 8, font_h + 6, BLACK);
			text(x0 + PX, y0 + y, s->ebuf, BLACK);
			fill(x0 + PX + str_w(s->ebuf), y0 + y - 1, x0 + PX + str_w(s->ebuf) + 1, y0 + y - 1 + font_h,
			     BLACK);
		} else if (i == 1)
			st_row(w, ROW1, P_MON, P_YEAR, "/");
		else
			st_row(w, ROW2, P_HOUR, P_AMPM, ":");
	}
	for (up = 1; up >= 0; up--) {		/* the arrows: one up, one down */
		int by = up ? ROW1 - 4 : ROW1 + 19, on = s->held == (up ? B_UP : B_DOWN), k;

		fill(x0 + AX, y0 + by, x0 + AX + 20, y0 + by + 21, on ? BLACK : WHITE);
		rect(x0 + AX, y0 + by, 20, 21, BLACK);
		for (k = 0; k < 5; k++) {
			int y = up ? by + 7 + k : by + 13 - k;

			fill(x0 + AX + 10 - k, y0 + y, x0 + AX + 11 + k, y0 + y + 1, on ? WHITE : BLACK);
		}
	}
	text(x0 + 12, y0 + MSG_Y, s->msg, BLACK);
#ifdef SND_PANEL
	/* the time zone: its name in a box, a click the next one; and set
	 * online, or not */
	text(x0 + 12, y0 + ROWZ, "Zone:", BLACK);
	fill(x0 + PX - 4, y0 + ROWZ - 3, x0 + PX - 4 + ZW, y0 + ROWZ + font_h + 3, WHITE);
	rect(x0 + PX - 4, y0 + ROWZ - 3, ZW, font_h + 6, BLACK);
	text(x0 + PX + 4, y0 + ROWZ, tzones[tz_zone].name, BLACK);
	for (i = 0; i < 5; i++)			/* (its triangle: a list, under it) */
		fill(x0 + PX - 4 + ZW - 16 + i, y0 + ROWZ + 3 + i, x0 + PX - 4 + ZW - 7 - i,
		     y0 + ROWZ + 4 + i, BLACK);
	fill(x0 + 12, y0 + ROWA + 1, x0 + 23, y0 + ROWA + 12, WHITE);
	rect(x0 + 12, y0 + ROWA + 1, 11, 11, BLACK);
	if (tz_auto) {			/* (a cross, as the Mac's check box) */
		int k;

		for (k = 0; k < 9; k++) {
			fill(x0 + 13 + k, y0 + ROWA + 2 + k, x0 + 14 + k, y0 + ROWA + 3 + k, BLACK);
			fill(x0 + 21 - k, y0 + ROWA + 2 + k, x0 + 22 - k, y0 + ROWA + 3 + k, BLACK);
		}
	}
	text(x0 + 30, y0 + ROWA, "Set the clock from the Internet", BLACK);
	/* the volume: Off, and seven bars rising, those up to it black */
	text(x0 + 12, y0 + ROW3, "Volume:", BLACK);
	fill(x0 + SX - 2, y0 + ROW3 - 2, x0 + SX + 28, y0 + ROW3 + font_h + 2, snd_vol ? WHITE : BLACK);
	rect(x0 + SX - 2, y0 + ROW3 - 2, 30, font_h + 4, BLACK);
	text(x0 + SX + 13 - str_w("Off") / 2, y0 + ROW3, "Off", snd_vol ? BLACK : WHITE);
	for (i = 1; i <= 7; i++) {
		int bx = x0 + VX + (i - 1) * 20, bh = 4 + i * 2, by = y0 + ROW3 + font_h + 1 - bh;

		fill(bx, by, bx + 14, by + bh, i <= snd_vol ? BLACK : WHITE);
		rect(bx, by, 14, bh, BLACK);
	}
	/* the alert sound: its name in a box, a list as the zone's */
	text(x0 + 12, y0 + ROW4, "Alert:", BLACK);
	fill(x0 + SX - 2, y0 + ROW4 - 3, x0 + SX - 2 + AW, y0 + ROW4 + font_h + 3, WHITE);
	rect(x0 + SX - 2, y0 + ROW4 - 3, AW, font_h + 6, BLACK);
	text(x0 + SX + 6, y0 + ROW4, alert_names[snd_alert], BLACK);
	for (i = 0; i < 5; i++)			/* (its triangle: a list) */
		fill(x0 + SX - 2 + AW - 16 + i, y0 + ROW4 + 3 + i, x0 + SX - 2 + AW - 7 - i,
		     y0 + ROW4 + 4 + i, BLACK);
#endif
#ifdef SND_PANEL
	if (s->zopen) {				/* the zones' list, over what's under it */
		int lx = x0 + ZL_X, ly = y0 + ZL_Y, sx = lx + ZW - ZL_SB, k;
		int track = ZL_H - 2 * ZL_SB, th = track * ZL_N / NTZ;
		int ty = ly + ZL_SB + (track - th) * s->ztop / (NTZ - ZL_N);

		fill(lx, ly, lx + ZW, ly + ZL_H, WHITE);
		rect(lx, ly, ZW, ZL_H, BLACK);
		fill(lx + 2, ly + ZL_H, lx + ZW + 1, ly + ZL_H + 1, BLACK);	/* (its shadow) */
		fill(lx + ZW, ly + 2, lx + ZW + 1, ly + ZL_H + 1, BLACK);
		for (k = 0; k < ZL_N; k++) {
			int z = s->ztop + k, ry = ly + 1 + k * ZL_RH;

			text(lx + 8, ry + 2, tzones[z].name, BLACK);
			if (z == s->zsel)
				fill(lx + 1, ry, sx, ry + ZL_RH, INVERT);
		}
		rect(sx, ly, ZL_SB, ZL_H, BLACK);	/* the scroll bar: arrows, a thumb */
		fill(sx + 1, ly + ZL_SB, sx + ZL_SB - 1, ly + ZL_H - ZL_SB, DIM);
		fill(sx, ly + ZL_SB - 1, sx + ZL_SB, ly + ZL_SB, BLACK);
		fill(sx, ly + ZL_H - ZL_SB, sx + ZL_SB, ly + ZL_H - ZL_SB + 1, BLACK);
		fill(sx + 1, ty, sx + ZL_SB - 1, ty + th, WHITE);
		rect(sx, ty, ZL_SB, th, BLACK);
		for (k = 0; k < 4; k++) {
			fill(sx + 8 - k, ly + 5 + k, sx + 9 + k, ly + 6 + k, BLACK);
			fill(sx + 8 - k, ly + ZL_H - 6 - k, sx + 9 + k, ly + ZL_H - 5 - k, BLACK);
		}
	}
	if (s->aopen) {				/* the alert sounds' list, over what's above */
		int lx = x0 + AL_X, ly = y0 + AL_Y, k;

		fill(lx, ly, lx + AW, ly + AL_H, WHITE);
		rect(lx, ly, AW, AL_H, BLACK);
		fill(lx + 2, ly + AL_H, lx + AW + 1, ly + AL_H + 1, BLACK);	/* (its shadow) */
		fill(lx + AW, ly + 2, lx + AW + 1, ly + AL_H + 1, BLACK);
		for (k = 0; k < NALERT; k++) {
			int ry = ly + 1 + k * AL_RH;

			text(lx + 8, ry + 2, alert_names[k], BLACK);
			if (k == s->asel)
				fill(lx + 1, ry, lx + AW - 1, ry + AL_RH, INVERT);
		}
	}
#endif
#ifdef CPU_MENU
	if (cpu_menu_on()) {	/* the processor: the one running, a button for the other */
		const char *l = CPU_PPC ? "Restart in 68K" : "Restart in PPC";
		int on = s->held == B_CPU;

		text(x0 + 12, y0 + ROW5, "Processor:", BLACK);
		text(x0 + SX + 8, y0 + ROW5, CPU_PPC ? "PowerPC 601" : "Motorola 68040", BLACK);
#ifdef COLOR8
		button8(x0 + CPB_X, y0 + ROW5 - 4, CPB_W, SBTN_H, l, 0, on, 1);
		if (0)
#endif
		{
		fill(x0 + CPB_X, y0 + ROW5 - 4, x0 + CPB_X + CPB_W, y0 + ROW5 - 4 + SBTN_H, on ? BLACK : WHITE);
		rect(x0 + CPB_X, y0 + ROW5 - 4, CPB_W, SBTN_H, BLACK);
		text(x0 + CPB_X + (CPB_W - str_w(l)) / 2, y0 + ROW5 - 4 + (SBTN_H - font_h) / 2, l,
		     on ? WHITE : BLACK);
		}
	}
#endif
#if defined(CPU_MENU) && !defined(COLOR8)
	if (st_mono_back()) {	/* the screen in black and white, by choice: a button back */
		const char *l = "Use 256 Colors";
		int on = s->held == B_COLOR;

		text(x0 + 12, y0 + ROW7, "Display:", BLACK);
		text(x0 + SX + 8, y0 + ROW7, "Black & White", BLACK);
		fill(x0 + CPB_X, y0 + ROW7 - 4, x0 + CPB_X + CPB_W, y0 + ROW7 - 4 + SBTN_H, on ? BLACK : WHITE);
		rect(x0 + CPB_X, y0 + ROW7 - 4, CPB_W, SBTN_H, BLACK);
		text(x0 + CPB_X + (CPB_W - str_w(l)) / 2, y0 + ROW7 - 4 + (SBTN_H - font_h) / 2, l,
		     on ? WHITE : BLACK);
	}
#endif
#if defined(CPU_MENU) && defined(COLOR8) && !defined(SETWIN)
	{	/* the menu bar: its look, and a button for its window */
		static const char *const lab[TB_N] = { "Plain", "Brushed", "Aluminum", "Silver", "Cope-ium",
						       "OS-EX" };
		int bx = x0 + CPB_X, by = y0 + ROW6 - 4, on = s->held == B_BAR0;

		text(x0 + 12, y0 + ROW6, "Look:", BLACK);
		text(x0 + SX + 8, y0 + ROW6, lab[tb_style], BLACK);	/* (and Appearance... for the rest) */
		button8(bx, by, CPB_W, SBTN_H, "Appearance...", 0, on, 1);
	}
#endif
	for (i = ST_NONET; i < NB; i++) {
		int x = x0 + st_bx[i], y = y0 + SBTN_Y;

#ifdef COLOR8
		button8(x, y, SBTN_W, SBTN_H, st_blab[i], i == B_SET, i == s->held, 1);
		continue;
#endif
		fill(x, y, x + SBTN_W, y + SBTN_H, i == s->held ? BLACK : WHITE);
		rect(x, y, SBTN_W, SBTN_H, BLACK);
		if (i == B_SET) {
			rect(x - 2, y - 2, SBTN_W + 4, SBTN_H + 4, BLACK);
			rect(x - 3, y - 3, SBTN_W + 6, SBTN_H + 6, BLACK);
		}
		text(x + (SBTN_W - str_w(st_blab[i])) / 2, y + (SBTN_H - font_h) / 2, st_blab[i],
		     i == s->held ? WHITE : BLACK);
	}
}

static void st_step(struct settings *s, int d)
{
	struct date *t = &s->t;

	if (s->sel < 0)
		s->sel = P_HOUR;
	switch (s->sel) {
	case P_MON: t->mon = (t->mon + 12 + d) % 12; break;
	case P_DAY: t->mday = (t->mday - 1 + mdays[t->mon] + d) % mdays[t->mon] + 1; break;
	case P_YEAR: t->year += d; if (t->year < 1970) t->year = 1970; break;
	case P_HOUR: t->hour = (t->hour / 12) * 12 + (t->hour % 12 + 12 + d) % 12; break;
	case P_MIN: t->min = (t->min + 60 + d) % 60; break;
	default: t->hour = (t->hour + 12) % 24;
	}
	if (t->mday > mdays[t->mon])
		t->mday = mdays[t->mon];
	s->edited = 1;
	s->typed = 0;
	s->msg[0] = 0;
}

static void st_digit(struct settings *s, int c)
{
	struct date *t = &s->t;
	int v, lo, hi;

	if (s->sel < 0 || s->sel == P_AMPM)
		return;
	switch (s->sel) {
	case P_MON: v = t->mon + 1; lo = 1; hi = 12; break;
	case P_DAY: v = t->mday; lo = 1; hi = 31; break;
	case P_YEAR: v = t->year; lo = 1970; hi = 2100; break;
	case P_HOUR: v = t->hour % 12 ? t->hour % 12 : 12; lo = 1; hi = 12; break;
	default: v = t->min; lo = 0; hi = 59;
	}
	v = s->typed ? (s->sel == P_YEAR ? (v * 10 + c) % 10000 : (v % 10) * 10 + c) : c;
	s->typed = 1;
	if (!(s->sel == P_YEAR && v < 1000) && (v < lo || v > hi))
		v = c >= lo ? c : lo;
	switch (s->sel) {
	case P_MON: t->mon = v - 1; break;
	case P_DAY: t->mday = v; break;
	case P_YEAR: if (v >= lo) t->year = v; break;
	case P_HOUR: t->hour = (t->hour >= 12 ? 12 : 0) + v % 12; break;
	default: t->min = v;
	}
	s->edited = 1;
	s->msg[0] = 0;
}

static void st_set_clock(struct settings *s)
{
	char b[16], *p = put_num(b, secs_of(&s->t), 0);
	int fd = open("/proc/macplus_rtc", O_WRONLY);

	*p++ = '\n';
	if (fd < 0 || write(fd, b, p - b) != p - b)
		strcpy(s->msg, "The clock couldn't be set.");
	else {
		strcpy(s->msg, "The clock is set.");
		s->edited = 0;
		s->sel = -1;
		clock_text[0] = 0;	/* (the menu bar's, again) */
	}
	if (fd >= 0)
		close(fd);
}

static int st_num(const char **p)
{
	int v = -1;

	while (**p == ' ')
		(*p)++;
	while (**p >= '0' && **p <= '9')
		v = (v < 0 ? 0 : v * 10) + *(*p)++ - '0';
	return v;
}

static int st_commit(struct settings *s)
{
	const char *p = s->ebuf;
	int a, b, c;

	if (s->editing == 1) {
		a = st_num(&p);
		if (*p == '/' || *p == '-' || *p == '.')
			p++;
		b = st_num(&p);
		if (*p == '/' || *p == '-' || *p == '.')
			p++;
		c = st_num(&p);
		if (c >= 0 && c < 100)
			c += 2000;
		if (a < 1 || a > 12 || b < 1 || b > mdays[a - 1] || c < 1970 || c > 2100) {
			strcpy(s->msg, "A date as 11/28/2026, please.");
			return 0;
		}
		s->t.mon = a - 1;
		s->t.mday = b;
		s->t.year = c;
	} else {
		a = st_num(&p);
		if (*p == ':' || *p == '.')
			p++;
		b = st_num(&p);
		while (*p == ' ')
			p++;
		c = (*p | 0x20) == 'a' ? 1 : (*p | 0x20) == 'p' ? 2 : 0;
		if (b < 0)
			b = 0;
		if (a < 0 || b > 59 || (c && (a < 1 || a > 12)) || (!c && a > 23)) {
			strcpy(s->msg, "A time as 10:29 PM, or 22:29, please.");
			return 0;
		}
		s->t.hour = c ? a % 12 + (c == 2 ? 12 : 0) : a;
		s->t.min = b;
	}
	s->edited = 1;
	s->msg[0] = 0;
	return 1;
}

static void st_begin_edit(struct settings *s, int row)
{
	char p[8], *q;

	s->editing = row;
	s->sel = -1;
	if (row == 1) {
		q = put_num(s->ebuf, s->t.mon + 1, 0);
		*q++ = '/';
		q = put_num(q, s->t.mday, 0);
		*q++ = '/';
		put_num(q, s->t.year, 0);
	} else {
		st_part(s, P_HOUR, p);
		q = put_str(s->ebuf, p);
		*q++ = ':';
		*q++ = '0' + s->t.min / 10;
		*q++ = '0' + s->t.min % 10;
		put_str(q, s->t.hour < 12 ? " AM" : " PM");
	}
	s->edited = 1;
	s->msg[0] = 0;
}

static int st_in(int x, int y, int bx, int by, int bw, int bh)
{
	return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void wallpaper(void);
static void network(void);

#ifdef SND_PANEL
/* a zone chosen: the clock moved to its time (the moment the same) */
static void st_zone(struct settings *s, int z)
{
	if (z == tz_zone)
		return;
	tz_set(z);
	s->edited = 0;
	s->sel = -1;
	date_of(time(NULL), &s->t);
	strcpy(s->msg, "The clock is moved to the zone's time.");
	prefs_save();
}
#endif

static void st_click(struct win *w, int x, int y, int dbl)
{
	struct settings *s = w->data;
	int i, row = st_in(x, y, PX - 4, ROW1 - 3, AX - PX - 8, font_h + 6) ? 1 :
		     st_in(x, y, PX - 4, ROW2 - 3, AX - PX - 8, font_h + 6) ? 2 : 0;

	/* a double-click on the date or the time: typed */
	if (row && !s->editing && row == s->last_row && now_ms() - s->last_click < 500) {
		st_begin_edit(s, row);
		s->last_row = 0;
		win_redraw(w);
		return;
	}
	s->last_row = row;
	s->last_click = now_ms();
#ifdef SND_PANEL
	if (s->aopen) {				/* the alert sounds' list: one, heard */
		if (st_in(x, y, AL_X, AL_Y, AW, AL_H)) {
			int k = (y - AL_Y - 1) / AL_RH;

			if (k >= 0 && k < NALERT) {
				snd_alert = k;
				alert_play(snd_alert);
				prefs_save();
			}
		}
		s->aopen = 0;			/* (a click elsewhere: only shut) */
		win_redraw(w);
		return;
	}
	if (s->zopen) {				/* the zones' list: a zone, its scroll bar */
		int sx = ZL_X + ZW - ZL_SB, track = ZL_H - 2 * ZL_SB, th = track * ZL_N / NTZ;
		int ty = ZL_Y + ZL_SB + (track - th) * s->ztop / (NTZ - ZL_N);

		if (st_in(x, y, ZL_X, ZL_Y, ZW - ZL_SB, ZL_H)) {
			int k = (y - ZL_Y - 1) / ZL_RH;

			if (k >= 0 && k < ZL_N)
				st_zone(s, s->ztop + k);
			s->zopen = 0;
		} else if (st_in(x, y, sx, ZL_Y, ZL_SB, ZL_H)) {
			s->ztop += y < ZL_Y + ZL_SB ? -1 : y >= ZL_Y + ZL_H - ZL_SB ? 1 :
				   y < ty ? -ZL_N : y >= ty + th ? ZL_N : 0;
			s->ztop = s->ztop < 0 ? 0 : s->ztop > NTZ - ZL_N ? NTZ - ZL_N : s->ztop;
		} else
			s->zopen = 0;		/* (a click elsewhere: only shut) */
		win_redraw(w);
		return;
	}
	if (st_in(x, y, PX - 4, ROWZ - 3, ZW, font_h + 6)) {	/* the zones' list, dropped */
		s->zopen = 1;
		s->zsel = tz_zone;
		s->ztop = tz_zone - ZL_N / 2;
		s->ztop = s->ztop < 0 ? 0 : s->ztop > NTZ - ZL_N ? NTZ - ZL_N : s->ztop;
		win_redraw(w);
		return;
	}
	if (st_in(x, y, 10, ROWA - 2, 30 + str_w("Set the clock from the Internet"), font_h + 4)) {
		tz_auto = !tz_auto;
		s->msg[0] = 0;
		if (tz_auto) {
			if (net_up()) {
				sntp_next = 0;
				sntp_start();
			} else
				strcpy(s->msg, "Once connected to the network, it's set.");
		}
		prefs_save();
		win_redraw(w);
		return;
	}
	if (st_in(x, y, SX - 2, ROW3 - 4, 30, font_h + 8) || st_in(x, y, VX - 3, ROW3 - 4, 7 * 20, font_h + 8)) {
		int v = x < VX - 3 ? 0 : (x - VX + 3) / 20 + 1;	/* the volume: Off, or a bar */

		snd_set_vol(v > 7 ? 7 : v);
		vol_tick();
		prefs_save();
		win_redraw(w);
		return;
	}
	if (st_in(x, y, SX - 2, ROW4 - 3, AW, font_h + 6)) {	/* the alert sounds' list, popped up */
		s->aopen = 1;
		s->asel = snd_alert;
		win_redraw(w);
		return;
	}
#endif
	for (i = ST_NONET; i < NB; i++)
		if (st_in(x, y, st_bx[i], SBTN_Y, SBTN_W, SBTN_H))
			s->held = i;
#ifdef CPU_MENU
	if (cpu_menu_on() && st_in(x, y, CPB_X, ROW5 - 4, CPB_W, SBTN_H))
		s->held = B_CPU;
#ifdef COLOR8
#ifndef SETWIN
	if (st_in(x, y, CPB_X, ROW6 - 4, CPB_W, SBTN_H))
		s->held = B_BAR0;
#endif
#else
	if (st_mono_back() && st_in(x, y, CPB_X, ROW7 - 4, CPB_W, SBTN_H))
		s->held = B_COLOR;
#endif
#endif
	if (st_in(x, y, AX, ROW1 - 4, 20, 21))
		s->held = B_UP;
	else if (st_in(x, y, AX, ROW1 + 19, 20, 21))
		s->held = B_DOWN;
	if (s->editing && !(s->held < 0 && row == s->editing)) {
		if (st_commit(s))	/* (a click elsewhere: what's typed is taken) */
			s->editing = 0;
		else {
			win_redraw(w);
			return;
		}
	}
	if (s->held < 0)
		for (i = 0; i < NP; i++)
			if (st_in(x, y, s->px[i], (i < P_HOUR ? ROW1 : ROW2) - 1, s->pw[i], font_h + 2)) {
				s->sel = i;
				s->typed = 0;
				s->edited = 1;
			}
	win_redraw(w);
}

static void st_up(struct win *w, int x, int y)
{
	struct settings *s = w->data;
	int b = s->held;

	if (b < 0)
		return;
	s->held = -1;
	x -= w->x;
	y -= w->y;
#if defined(CPU_MENU) && defined(COLOR8)
	if (b == B_BAR0) {
		if (st_in(x, y, CPB_X, ROW6 - 4, CPB_W, SBTN_H))
			menubar_win();
		if (st_win)
			win_redraw(w);
		return;
	}
#endif
#if defined(CPU_MENU) && !defined(COLOR8)
	if (b == B_COLOR) {	/* (256 colors at the next start: kept, and a restart asked) */
		win_redraw(w);
		if (st_in(x, y, CPB_X, ROW7 - 4, CPB_W, SBTN_H)) {
			dp_load();
			DP.want &= ~DP_MONO;
			dp_save();
			if (DP.ok && !DP.msg[0])
				alert("Restart the " MACHINE " now, in 256 colors?", "Cancel", "Restart", restart_ok);
		}
		return;
	}
#endif
#ifdef CPU_MENU
	if (b == B_CPU) {
		if (st_in(x, y, CPB_X, ROW5 - 4, CPB_W, SBTN_H))
			cpu_ask(!CPU_PPC);
		if (st_win)
			win_redraw(w);
		return;
	}
#endif
	if (b == B_UP && st_in(x, y, AX, ROW1 - 4, 20, 21))
		st_step(s, 1);
	else if (b == B_DOWN && st_in(x, y, AX, ROW1 + 19, 20, 21))
		st_step(s, -1);
	else if (b < NB && st_in(x, y, st_bx[b], SBTN_Y, SBTN_W, SBTN_H)) {
		if (b == B_SET)
			st_set_clock(s);
		else if (b == B_WALL)
			wallpaper();
		else
			network();
	}
	if (st_win)
		win_redraw(w);
}

static void st_key(struct win *w, const char *k, int n)
{
	struct settings *s = w->data;
	int ch = (u8)k[0];

	if (n == 3 && k[0] == 033 && k[1] == '[')
		ch = k[2] == 'A' ? 1001 : k[2] == 'B' ? 1002 : k[2] == 'C' ? 1003 : k[2] == 'D' ? 1004 : 0;
	else if (n != 1)
		return;
	if (s->editing && !(ch > 0 && ch < 32 && ch != '\r' && ch != '\n' && ch != '\t' && ch != 8 &&
			    ch != 27)) {
		int l = strlen(s->ebuf);

		if (ch == '\r' || ch == '\n') {
			if (st_commit(s))
				s->editing = 0;
		} else if (ch == '\t') {
			if (st_commit(s))
				st_begin_edit(s, 3 - s->editing);
		} else if (ch == 033) {
			s->editing = 0;
			s->msg[0] = 0;
		} else if ((ch == 8 || ch == 127) && l)
			s->ebuf[l - 1] = 0;
		else if (ch >= ' ' && ch < 127 && l < (int)sizeof(s->ebuf) - 1) {
			s->ebuf[l] = ch;
			s->ebuf[l + 1] = 0;
		}
		win_redraw(w);
		return;
	}
	if (ch == 'W' - '@' || ch == 'Q' - '@') {
		win_close(w);
		return;
	}
#ifdef SND_PANEL
	if (s->aopen) {				/* the alert sounds' list: as the zones' */
		if (ch == 1001 || ch == 1002) {
			s->asel += ch == 1001 ? -1 : 1;
			s->asel = s->asel < 0 ? 0 : s->asel >= NALERT ? NALERT - 1 : s->asel;
		} else if (ch == '\r' || ch == '\n') {
			snd_alert = s->asel;
			alert_play(snd_alert);
			prefs_save();
			s->aopen = 0;
		} else if (ch == 033)
			s->aopen = 0;
		else
			return;
		win_redraw(w);
		return;
	}
	if (s->zopen) {				/* the zones' list: Up, Down, Return, Escape */
		if (ch == 1001 || ch == 1002) {
			s->zsel += ch == 1001 ? -1 : 1;
			s->zsel = s->zsel < 0 ? 0 : s->zsel >= NTZ ? NTZ - 1 : s->zsel;
			if (s->zsel < s->ztop)
				s->ztop = s->zsel;
			if (s->zsel >= s->ztop + ZL_N)
				s->ztop = s->zsel - ZL_N + 1;
		} else if (ch == '\r' || ch == '\n') {
			st_zone(s, s->zsel);
			s->zopen = 0;
		} else if (ch == 033)
			s->zopen = 0;
		else
			return;
		win_redraw(w);
		return;
	}
#endif
	if (ch == '\r' || ch == '\n')
		st_set_clock(s);
	else if ((ch == '\t' && !(shift_state() & 1)) || ch == 1003)
		s->sel = (s->sel + 1) % NP, s->typed = 0;
	else if (ch == '\t' || ch == 1004)	/* (Shift-Tab: back) */
		s->sel = (s->sel + NP - 1) % NP, s->typed = 0;
	else if (ch == 1001)
		st_step(s, 1);
	else if (ch == 1002)
		st_step(s, -1);
	else if (ch == 'a' || ch == 'A' || ch == 'p' || ch == 'P') {
		if ((ch | 0x20) == 'a' ? s->t.hour >= 12 : s->t.hour < 12)
			s->t.hour = (s->t.hour + 12) % 24;
		s->edited = 1;
	} else if (ch >= '0' && ch <= '9')
		st_digit(s, ch - '0');
	else
		return;
	win_redraw(w);
}

/* following the clock, till something's changed */
static void st_tick(struct win *w)
{
	struct settings *s = w->data;

	if (s->edited || now_ms() - s->at < 5000)
		return;
	s->at = now_ms();
	{
		int m = s->t.min;

		date_of(time(NULL), &s->t);
		if (s->t.min != m)
			win_redraw(w);
	}
}

static void st_close(struct win *w)
{
	free(w->data);
	st_win = NULL;
}

static const struct win_ops st_ops = { st_draw, st_key, st_close, st_click, st_tick, NULL, st_up,
	.app = "Settings" };

#ifdef SND_PANEL
/* (the time server's news, in the Settings window if it's open; its time
 * shown the clock's again) */
static void st_said(const char *m)
{
	struct settings *s;

	if (!st_win)
		return;
	s = st_win->data;
	strcpy(s->msg, m);
	s->edited = 0;
	s->sel = -1;
	date_of(time(NULL), &s->t);
	win_redraw(st_win);
}
#endif

#if defined(CPU_MENU) && defined(COLOR8)
/*
 * Appearance (Settings' Appearance...): one window, three tabs.
 *  Windows: the title bars' look -- Plain, Brushed, Aluminum, Silver (the
 *   photos': there only if built in), Cope-ium, OS-EX -- and how
 *   a window's dragged: its outline, or live.
 *  Menu Bar: Light, Dark, Translucent, and, translucent, how opaque (a
 *   slider: the bar drawn again as it moves).
 *  Dock: when it shows (with OS-EX, always, never), its icons' size and
 *   how much they magnify (sliders: the Dock drawn again as they move), a
 *   launch's bounce, a window minimized shown going into it, and its apps
 *   as they were to start.
 * Each kept (NugPrefs' titlebars=, drag=, menubar=, dock=, dockset=,
 * dockapps=).
 */
#define AP_W	472
#define AP_TW	104		/* a tab */
#define AP_TH	22
#define AP_TY	10
#define AP_PY	(AP_TY + AP_TH)	/* the tabs' panel, under them */
#define AP_Y	(AP_PY + 16)	/* a tab's first row */
#define AP_RH	30
/* the Dock tab's row i (room under each slider for its end words) */
#define AP_DY(i)	(AP_Y + (i) * AP_RH + ((i) >= 2) * 8 + ((i) >= 3) * 14)
#define AP_H	(AP_DY(6) + 8)
#define AP_LX	22		/* a row's label */
#define AP_BW	84
enum { AT_WIN, AT_BAR, AT_DOCK, AT_N };
/* (the controls: a tab's; the title bars' TB_N; dragging's two; the bar's
 * three; the Dock's showing three, bounce two, minimizing two, its apps;
 * the sliders) */
enum { AB_TAB = 0, AB_TB = AB_TAB + AT_N, AB_DRAG = AB_TB + TB_N, AB_BAR = AB_DRAG + 2,
       AB_SHOW = AB_BAR + 3, AB_BOUNCE = AB_SHOW + 3, AB_FX = AB_BOUNCE + 2, AB_RESET = AB_FX + 2,
       AB_N, AS_OPAC = 0, AS_SIZE, AS_MAG, AS_N };
static struct win *ap_win;
static int ap_tab, ap_held = -1, ap_drag = -1;
static int ap_host;		/* (Settings' page: 1 Appearance, its Windows and Menu
				 * Bar tabs; 2 Dock, no tabs; 0 a window of its own) */
static void dk_layout(int mx_);
static void dk_list_init(void);

static int ap_can(int tb)		/* (a title bar's there to be had) */
{
#ifndef HAVE_METAL8
	if (tb == TB_ALUMINUM)
		return 0;
#endif
#ifndef HAVE_SILVER8
	if (tb == TB_SILVER)
		return 0;
#endif
	return 1;
}

/* control id: where (in the window), its label, on or not; 0 not on this tab */
static int ap_ctl(int id, struct rect *r, const char **lab, int *on)
{
	static const char *const tabs[AT_N] = { "Windows", "Menu Bar", "Dock" };
	static const char *const tbs[TB_N] = { "Plain", "Brushed", "Aluminum", "Silver", "Cope-ium", "OS-EX" };
	static const char *const more[] = { "Outline", "Live", "Light", "Dark", "Translucent", "With OS-EX",
					    "Always", "Never", "Bounce", "Don't", "Scale", "None",
					    "Restore Default Apps" };
	int x = 0, y = 0, w = AP_BW, k;

	*on = 0;
	if (id < AB_TB) {
		int nt = ap_host == 1 ? AT_DOCK : ap_host == 2 ? 0 : AT_N;	/* (the tabs shown) */

		k = id - AB_TAB;
		if (k >= nt)
			return 0;
		*r = R(AP_W / 2 - nt * AP_TW / 2 + k * AP_TW, AP_TY, AP_W / 2 - nt * AP_TW / 2 + (k + 1) * AP_TW,
		       AP_PY);
		*lab = tabs[k];
		*on = ap_tab == k;
		return 1;
	}
	if (id < AB_DRAG) {
		k = id - AB_TB;
		if (ap_tab != AT_WIN)
			return 0;
		x = 112 + (k % 4) * (AP_BW - 4 + 6), y = AP_Y + (k / 4) * 28, w = AP_BW - 4;
		*lab = tbs[k];
		*on = tb_style == k;
	} else if (id < AB_BAR) {
		k = id - AB_DRAG;
		if (ap_tab != AT_WIN)
			return 0;
		x = 112 + k * (AP_BW - 4 + 6), y = AP_Y + 2 * 28 + 18, w = AP_BW - 4;
		*lab = more[k];
		*on = live_drag == k;
	} else if (id < AB_SHOW) {
		k = id - AB_BAR;
		if (ap_tab != AT_BAR)
			return 0;
		x = 112 + k * (AP_BW - 4 + 6), y = AP_Y, w = AP_BW - 4;
		*lab = more[2 + k];
		*on = bar_style == k;
	} else {
		static const int row[] = { 0, 0, 0, 3, 3, 4, 4, 5 };

		k = id - AB_SHOW;
		if (ap_tab != AT_DOCK)
			return 0;
		x = 150 + (id < AB_BOUNCE ? k : id < AB_FX ? k - 3 : id < AB_RESET ? k - 5 : 0) * 106;
		y = AP_DY(row[k]);
		w = id == AB_RESET ? 3 * 100 + 12 : 100;
		*lab = more[5 + k];
		*on = id < AB_BOUNCE ? dock_pref == k : id < AB_FX ? dk_bounce_on == (id == AB_BOUNCE) :
		      id < AB_RESET ? dk_fx == (id == AB_FX) : 0;
	}
	*r = R(x, y, x + w, y + SBTN_H);
	return 1;
}

/* a slider: its track (in the window), its steps, where it is; 0 not on this tab */
static int ap_sl(int sl, int *tx, int *ty, int *tw, int *km, int *k)
{
	if (sl == AS_OPAC) {
		if (ap_tab != AT_BAR)
			return 0;
		*tx = 120, *ty = AP_Y + 28 + 18 + 4, *tw = 200, *km = 10, *k = bar_opac;
		return 1;
	}
	if (ap_tab != AT_DOCK)
		return 0;
	*tx = 150, *tw = 200, *ty = AP_DY(sl == AS_SIZE ? 1 : 2) + 8;
	*km = sl == AS_SIZE ? 22 : 10;	/* (20 to 64 pixels) */
	*k = sl == AS_SIZE ? (dk_size - 20) / 2 : dk_magk;
	return 1;
}

static void ap_draw(struct win *w, struct rect r)
{
	static const char *const wl[] = { "Title bars:", "Dragging:" }, *const bl[] = { "Style:", "Opacity:" };
	static const char *const dl[] = { "Show the Dock:", "Size:", "Magnification:", "Opening apps:",
					  "Minimizing:", "Dock apps:" };
	int x0 = w->x, y0 = w->y, i, sl;

	fill_c(r.x0, r.y0, r.x1, r.y1, C_FACE);
	/* the panel, the tabs on it (the one shown joined to it) */
	fill_c(x0 + 8, y0 + AP_PY, x0 + AP_W - 8, y0 + AP_H - 8, C_LITE);
	rect_c(x0 + 8, y0 + AP_PY, AP_W - 16, AP_H - 8 - AP_PY, C_SHAD);
	fill_c(x0 + 9, y0 + AP_PY + 1, x0 + AP_W - 9, y0 + AP_PY + 2, C_WHITE);
	fill_c(x0 + 9, y0 + AP_PY + 1, x0 + 10, y0 + AP_H - 9, C_WHITE);
	for (i = AB_TAB; i < AB_TB; i++) {
		struct rect b;
		const char *l;
		int on;

		if (!ap_ctl(i, &b, &l, &on))
			continue;
		b.x0 += x0, b.x1 += x0, b.y0 += y0, b.y1 += y0;
		if (!on)
			b.y0 += 2;
		fill_c(b.x0 + 1, b.y0 + 1, b.x1 - 1, b.y1 + (on ? 1 : 0), on ? C_LITE : C_MID);
		fill_c(b.x0 + 3, b.y0, b.x1 - 3, b.y0 + 1, C_SHAD);		/* (round at the top) */
		cpx(b.x0 + 2, b.y0, C_SHAD), cpx(b.x0 + 1, b.y0 + 1, C_SHAD);
		cpx(b.x1 - 3, b.y0, C_SHAD), cpx(b.x1 - 2, b.y0 + 1, C_SHAD);
		fill_c(b.x0, b.y0 + 2, b.x0 + 1, b.y1, C_SHAD);
		fill_c(b.x1 - 1, b.y0 + 2, b.x1, b.y1, C_SHAD);
		fill_c(b.x0 + 3, b.y0 + 1, b.x1 - 3, b.y0 + 2, C_WHITE);
		fill_c(b.x0 + 1, b.y0 + 3, b.x0 + 2, b.y1 + (on ? 1 : 0), C_WHITE);
		text_ink(b.x0 + (b.x1 - b.x0 - str_w(l)) / 2, b.y0 + (b.y1 - b.y0 - font_h) / 2 + 1, l,
			 on || ap_held == i ? C_BLACK : C_DARK);
	}
	/* the rows' labels */
	for (i = 0; i < 6; i++) {
		const char *l = ap_tab == AT_WIN ? (i < 2 ? wl[i] : NULL) : ap_tab == AT_BAR ? (i < 2 ? bl[i] : NULL) : dl[i];
		int y = ap_tab == AT_DOCK ? AP_DY(i) : ap_tab == AT_WIN ? AP_Y + i * (2 * 28 + 18) :
			AP_Y + i * (28 + 18 - SBTN_H / 2 + 2);

		if (l)
			text_ink(x0 + AP_LX, y0 + y + (SBTN_H - font_h) / 2, l,
				 ap_tab == AT_BAR && i == 1 && bar_style != BAR_GLASS ? C_SHAD : C_BLACK);
	}
	for (i = AB_TB; i < AB_N; i++) {
		struct rect b;
		const char *l;
		int on, en = !(i < AB_DRAG && !ap_can(i - AB_TB));

		if (!ap_ctl(i, &b, &l, &on))
			continue;
		button8(x0 + b.x0, y0 + b.y0, b.x1 - b.x0, b.y1 - b.y0, l, 0, en && (on || ap_held == i), en);
	}
	for (sl = 0; sl < AS_N; sl++) {
		int tx, ty, tw, km, k, kx, j, en;
		pix ink;
		const char *a, *z;

		if (!ap_sl(sl, &tx, &ty, &tw, &km, &k))
			continue;
		en = sl != AS_OPAC || bar_style == BAR_GLASS;	/* (opacity: Translucent's) */
		ink = en ? C_BLACK : C_SHAD;
		tx += x0, ty += y0, kx = tx + k * tw / km;
		fill_c(tx, ty - 2, tx + tw, ty + 2, en ? C_SHAD : C_LITE);
		rect_c(tx, ty - 2, tw, 4, ink);
		for (j = 0; j <= km; j++)
			fill_c(tx + j * tw / km, ty + 5, tx + j * tw / km + 1, ty + 8, ink);
		fill_c(kx - 5, ty - 7, kx + 6, ty + 4, en ? C_FACE : C_LITE);
		rect_c(kx - 5, ty - 7, 11, 11, ink);
		if (en)
			bevel(kx - 4, ty - 6, kx + 5, ty + 3, 0);
		if (sl == AS_OPAC)
			a = "Clear", z = "Solid";
		else if (sl == AS_SIZE)
			a = "Small", z = "Large";
		else
			a = "Off", z = "A lot";
		text_ink(tx - str_w(a) / 2, ty + 10, a, ink);
		text_ink(tx + tw - str_w(z) / 2, ty + 10, z, ink);
	}
}

/* the control at x, y (in the window): AB_N's, or -1 */
static int ap_button(int x, int y)
{
	int i, on;
	struct rect b;
	const char *l;

	for (i = 0; i < AB_N; i++)
		if (ap_ctl(i, &b, &l, &on) && r_in(b, x, y) && !(i >= AB_TB && i < AB_DRAG && !ap_can(i - AB_TB)))
			return i;
	return -1;
}

static void mb_changed(int all)
{
	prefs_save();
	repaint(all ? R(0, 0, SW, SH) : R(0, 0, SW, MBH));
	if (st_win)
		win_redraw(st_win);
}

/* (the Dock changed: drawn again, all it could have covered) */
static void ds_dock(void)
{
	dk_mx = -1;
	if (DOCK_SHOWN)
		dk_layout(-1);
	repaint(R(0, max(MBH, SH - 150), SW, SH));
}

/* a slider dragged to x (on the screen) */
static void ap_at(struct win *w, int x)
{
	int tx, ty, tw, km, k, n;

	if (!ap_sl(ap_drag, &tx, &ty, &tw, &km, &k))
		return;
	n = ((x - w->x - tx) * km + tw / 2) / tw;
	n = n < 0 ? 0 : n > km ? km : n;
	if (n == k)
		return;
	if (ap_drag == AS_OPAC) {
		bar_opac = n;
		repaint(R(0, 0, SW, MBH));	/* (as it moves: kept when let go) */
	} else {
		if (ap_drag == AS_SIZE)
			dk_size = 20 + 2 * n;
		else
			dk_magk = n;
		ds_dock();
	}
	win_redraw_r(w, R(tx - 8, ty - 8, tx + tw + 8, ty + 9));
}

static void ap_click(struct win *w, int x, int y, int dbl)
{
	int sl;

	(void)dbl;
	if ((ap_held = ap_button(x, y)) >= 0) {
		win_redraw(w);
		return;
	}
	for (sl = 0; sl < AS_N; sl++) {
		int tx, ty, tw, km, k;

		if (!ap_sl(sl, &tx, &ty, &tw, &km, &k) || (sl == AS_OPAC && bar_style != BAR_GLASS))
			continue;
		if (x >= tx - 8 && x < tx + tw + 8 && y >= ty - 10 && y < ty + 10) {
			ap_drag = sl;
			ap_at(w, x + w->x);
		}
	}
}

static void ap_up(struct win *w, int x, int y)
{
	int b = ap_held;

	if (ap_drag >= 0) {
		ap_at(w, x);
		ap_drag = -1;
		mb_changed(0);
		return;
	}
	ap_held = -1;
	if (b >= 0 && ap_button(x - w->x, y - w->y) == b) {
		if (b < AB_TB)
			ap_tab = b - AB_TAB;
		else if (b < AB_DRAG) {
			if (b - AB_TB != tb_style) {
				tb_style = b - AB_TB;
				mb_changed(1);	/* (every window's title bar) */
			}
		} else if (b < AB_BAR) {
			live_drag = b - AB_DRAG;
			prefs_save();
		} else if (b < AB_SHOW) {
			if (b - AB_BAR != bar_style) {
				bar_style = b - AB_BAR;
				mb_changed(0);
			}
		} else if (b < AB_BOUNCE) {
			if (b - AB_SHOW != dock_pref) {
				dock_pref = b - AB_SHOW;
				dk_mx = -1;
				mb_changed(1);
			}
		} else if (b < AB_FX) {
			dk_bounce_on = b == AB_BOUNCE;
			prefs_save();
		} else if (b < AB_RESET) {
			dk_fx = b == AB_FX;
			prefs_save();
		} else {
			dk_nlist = -1;
			dk_list_init();
			ds_dock();
			prefs_save();
		}
	}
	win_redraw(w);
}

static void ap_tick(struct win *w)
{
	if (ap_drag >= 0 && button)
		ap_at(w, mx);
}

static void ap_key(struct win *w, const char *k, int n)
{
	if (n == 1 && (k[0] == 'W' - '@' || k[0] == 'Q' - '@' || k[0] == 033))
		win_close(w);
	else if (n == 1 && k[0] == '\t' && ap_host != 2) {	/* (Tab: the next tab) */
		ap_tab = (ap_tab + 1) % (ap_host == 1 ? AT_DOCK : AT_N);
		win_redraw(w);
	}
}

static void ap_close(struct win *w)
{
	(void)w;
	ap_win = NULL;
	ap_held = ap_drag = -1;
}

static const struct win_ops ap_ops = { ap_draw, ap_key, ap_close, ap_click, ap_tick, NULL, ap_up,
	.app = "Settings" };

static void appearance(int tab)
{
#ifdef SETWIN
	if (sw_route(tab == AT_DOCK ? PG_DOCK : PG_APP, tab))
		return;
#endif
	ap_tab = tab;
	if (ap_win) {
		if (ap_win->tile)
			restore_tile(ap_win);
		else
			win_raise(ap_win);
		win_redraw(ap_win);
		return;
	}
	ap_win = new_win(AP_W, AP_H, "Appearance", &ap_ops);
	if (!ap_win)
		return;
	center_new(ap_win);
	win_add(ap_win);
}

static void menubar_win(void)
{
	appearance(AT_WIN);
}
#endif

/* (the Settings window's General page, or a window of its own: its date) */
static int st_init(struct win *w)
{
	struct settings *s = calloc(1, sizeof(*s));

	if (!s)
		return -1;
	s->sel = -1;
	s->held = -1;
	date_of(time(NULL), &s->t);
	s->at = now_ms();
	w->data = s;
	st_win = w;
	return 0;
}

static void settings(void)
{
	struct win *w;

#ifdef SETWIN
	if (sw_route(PG_GEN, 0))
		return;
#endif
	if (st_win) {
		if (st_win->tile)
			restore_tile(st_win);
		else
			win_raise(st_win);
		return;
	}
	w = new_win(ST_W, ST_H, "Settings", &st_ops);
	if (!w || st_init(w) < 0) {
		free(w);
		return;
	}
	center_new(w);
	win_add(w);
}

/* ---- Wallpaper: the desktop's pattern (desktop/wallpaper.c's) ---- */

/*
 * A palette of patterns to pick from, the chosen one in fat bits to draw
 * in (a click turns a pixel over, a drag paints), and a preview; Set
 * Desktop puts it on the desktop now, Save keeps it on a Mac disk
 * ("NugPrefs:Desktop"), and it comes back whenever that disk is put in.
 */
#define WP_W	392
#ifdef COLOR8
#define WSROWS	3		/* (the color Macs': a row of patterns in color too) */
#else
#define WSROWS	2
#endif
#define WP_H	(262 + (WSROWS - 2) * (WSW + WSG))
#define WFX	16
#define WFY	34
#define WC	11
#define WPVX	(WFX + 8 * WC + 16)
#define WPVY	WFY
#define WPVW	(WP_W - 16 - WPVX)
#define WPVH	(8 * WC + 1)
#define WSY	(WFY + WPVH + 14)
#define WSW	20
#define WSG	3
#define WSN	16
#define WSX	((WP_W - WSN * (WSW + WSG) + WSG) / 2)
#define WMY	(WSY + WSROWS * (WSW + WSG) + 6)
#define WBW_SAVE	96
#define WBW_SET	112
#define WBTN_H	20
#define WBTN_Y	(WP_H - 32)

static const u8 pats[][8] = {
	{ 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 },
	{ 0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22 },
	{ 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD },
	{ 0x80, 0x00, 0x08, 0x00, 0x80, 0x00, 0x08, 0x00 },
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
	{ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
	{ 0xFF, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00 },
	{ 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88 },
	{ 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 },
	{ 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 },
	{ 0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0x81 },
	{ 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 },
	{ 0xFF, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80 },
	{ 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
	{ 0xF0, 0xF0, 0xF0, 0xF0, 0x0F, 0x0F, 0x0F, 0x0F },
	{ 0xCC, 0xCC, 0x33, 0x33, 0xCC, 0xCC, 0x33, 0x33 },
	{ 0xFF, 0x80, 0x80, 0x80, 0xFF, 0x08, 0x08, 0x08 },
	{ 0x10, 0x28, 0x44, 0x82, 0x44, 0x28, 0x10, 0x00 },
	{ 0x3C, 0x42, 0x81, 0x81, 0x81, 0x81, 0x42, 0x3C },
	{ 0x00, 0x00, 0x18, 0x3C, 0x3C, 0x18, 0x00, 0x00 },
	{ 0x00, 0x81, 0x42, 0x24, 0x18, 0x00, 0x00, 0x00 },
	{ 0x00, 0x30, 0x48, 0x84, 0x03, 0x00, 0x00, 0x00 },
	{ 0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00 },
	{ 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC },
	{ 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0x00 },
	{ 0x22, 0x00, 0x88, 0x00, 0x22, 0x00, 0x88, 0x00 },
	{ 0x66, 0xFF, 0xFF, 0x7E, 0x3C, 0x18, 0x00, 0x00 },
	{ 0x10, 0x10, 0xFE, 0x38, 0x6C, 0x00, 0x00, 0x00 },
	{ 0x00, 0x1C, 0x3E, 0x7F, 0x3E, 0x1C, 0x00, 0x00 },
	{ 0x18, 0x18, 0xFF, 0x18, 0x18, 0x18, 0x00, 0x00 },
	{ 0xF0, 0x88, 0x88, 0xF0, 0x0F, 0x11, 0x11, 0x0F },
	{ 0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00 },
};
#define NPAT	(int)(sizeof(pats) / sizeof(pats[0]))

#ifdef COLOR8
/*
 * The patterns in color (the color Macs'), as Mac OS 8's desktop patterns:
 * two planes of bits, a pixel's color the four colors' -- c[0] neither, c[1]
 * a's, c[2] b's, c[3] both. a is its 1-bit likeness too (the apps' hello,
 * the glass windows').
 */
#define CB(r, g, b)	(20 + 36 * (r) + 6 * (g) + (b))	/* (nugpal8.h's cube: each 0-5) */
static const struct cpat { u8 a[8], b[8], c[4]; } cpats[] = {
	/* teal tweed */
	{ { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 }, { 0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00 },
	  { CB(0, 3, 3), CB(0, 2, 2), CB(1, 4, 4), CB(1, 4, 4) } },
	/* blue bricks */
	{ { 0xFF, 0x80, 0x80, 0x80, 0xFF, 0x08, 0x08, 0x08 }, { 0 },
	  { CB(1, 2, 4), 237, 0, 0 } },
	/* red bricks */
	{ { 0xFF, 0x80, 0x80, 0x80, 0xFF, 0x08, 0x08, 0x08 }, { 0x00, 0x00, 0x7F, 0x00, 0x00, 0x00, 0xF7, 0x00 },
	  { CB(4, 1, 1), 238, CB(3, 0, 0), 0 } },
	/* purple diagonals */
	{ { 0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0x81 }, { 0 },
	  { CB(3, 2, 4), CB(2, 0, 3), 0, 0 } },
	/* ocean waves */
	{ { 0x00, 0x30, 0x48, 0x84, 0x03, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x30, 0x78, 0xFC, 0xFF, 0xFF, 0xFF },
	  { CB(2, 4, 5), 255, CB(0, 2, 4), 255 } },
	/* night sky */
	{ { 0x80, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x40, 0x00 },
	  { CB(0, 0, 1), 255, CB(5, 5, 2), 0 } },
	/* hearts */
	{ { 0x66, 0xFF, 0xFF, 0x7E, 0x3C, 0x18, 0x00, 0x00 }, { 0 },
	  { CB(5, 4, 4), CB(5, 1, 2), 0, 0 } },
	/* tartan */
	{ { 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00 }, { 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18 },
	  { CB(0, 2, 1), CB(4, 0, 0), CB(1, 1, 3), CB(5, 4, 0) } },
	/* mint diamonds */
	{ { 0x10, 0x28, 0x44, 0x82, 0x44, 0x28, 0x10, 0x00 }, { 0x00, 0x10, 0x38, 0x7C, 0x38, 0x10, 0x00, 0x00 },
	  { CB(3, 5, 4), CB(1, 3, 2), CB(4, 5, 5), 0 } },
	/* desert sand */
	{ { 0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00 }, { 0x00, 0x40, 0x00, 0x04, 0x00, 0x40, 0x00, 0x04 },
	  { CB(5, 4, 3), CB(4, 3, 1), CB(5, 5, 4), 0 } },
	/* platinum stripes */
	{ { 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00 }, { 0 },
	  { 238, 237, 0, 0 } },
	/* navy pinstripe */
	{ { 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88 }, { 0 },
	  { CB(0, 0, 2), CB(2, 2, 4), 0, 0 } },
	/* lavender rings */
	{ { 0x3C, 0x42, 0x81, 0x81, 0x81, 0x81, 0x42, 0x3C }, { 0 },
	  { CB(4, 4, 5), CB(3, 1, 4), 0, 0 } },
	/* autumn leaves */
	{ { 0x10, 0x10, 0xFE, 0x38, 0x6C, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x80 },
	  { CB(5, 4, 2), CB(4, 1, 0), CB(2, 1, 0), 0 } },
	/* woven grass */
	{ { 0xF0, 0xF0, 0xF0, 0xF0, 0x0F, 0x0F, 0x0F, 0x0F }, { 0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00 },
	  { CB(1, 3, 1), CB(2, 4, 1), CB(0, 2, 0), CB(3, 5, 2) } },
	/* sunset plaid */
	{ { 0xCC, 0xCC, 0x33, 0x33, 0xCC, 0xCC, 0x33, 0x33 }, { 0xF0, 0xF0, 0xF0, 0xF0, 0x00, 0x00, 0x00, 0x00 },
	  { CB(5, 3, 1), CB(5, 1, 2), CB(4, 0, 3), CB(5, 5, 1) } },
};
#define NCPAT	(int)(sizeof(cpats) / sizeof(cpats[0]))

/* (a pattern in color's 64 pixels) */
static void cpat_px(const struct cpat *c, u8 *px)
{
	int r, k;

	for (r = 0; r < 8; r++)
		for (k = 0; k < 8; k++)
			px[r * 8 + k] = c->c[(c->a[r] >> (7 - k) & 1) | (c->b[r] >> (7 - k) & 1) << 1];
}

/* (x0, y0 to x1, y1 filled with it, its corner at ox, oy: cut to the clip) */
static void pat8_box(int x0, int y0, int x1, int y1, const u8 *px, int ox, int oy)
{
	int y, x;

	x0 = max(x0, max(clip.x0, 0)), x1 = min(x1, min(clip.x1, surf_w));
	y0 = max(y0, clip.y0), y1 = min(y1, clip.y1);
	for (y = y0; y < y1 && x0 < x1; y++) {
		u8 *d = fb[y * stride].p;
		const u8 *pr = px + ((y - oy) & 7) * 8;

		for (x = x0; x < x1; x++)
			d[x] = pr[(x - ox) & 7];
	}
}
#endif

#ifdef WALLPICS
/*
 * Or a picture: the disk's Wallpapers folder's MacPaint documents in a list,
 * the one chosen a third its size beside it.
 */
#define WPN	32		/* pictures listed, at most */
#define WLX	16		/* the list */
#define WLY	34
#define WLW	160
#define WLR	16		/* (a row) */
#define WLN	9		/* (rows shown) */
#define WLH	(WLN * WLR + 2)
#define WSB	13		/* (its scroll strip: more than WLN) */
#define WTX	(WP_W - 16 - TH_W - 2)
#define WTY	34
#endif

struct wallp {
	int held, sel, paint;
	u8 pat[8];
#ifdef COLOR8
	int c8;				/* (a pattern in color chosen: px8 its pixels, pat
					 * its 1-bit likeness; sel NPAT + its number) */
	u8 px8[64];
#endif
	char msg[96];
	char drive;			/* (saving: to which floppy) */
#ifdef WALLPICS
	int mode;			/* 0 a pattern, 1 a picture */
	int listed;			/* (the pictures: 1 asked for, 2 listed) */
	int n, cur, top, want;		/* (cur: the one chosen, -1 none; top: the first
					 * shown; want: its read's number, the latest's) */
	char names[WPN][32];
	long sizes[WPN];		/* (each one's file's: its preview at its end) */
	u8 *img;			/* cur's picture, once read (img_ok) */
	int img_ok, th_ok;		/* (th_ok: its preview's in thumb) */
	int then;			/* (read for Set Desktop: 1, Save: 2) */
	u16 thumb[TH_H * TH_WW];	/* (and a third its size, shown) */
#if defined(COLOR8) && defined(UNIXHD)
	u8 *th8;			/* (the color Macs': its color pixels made small --
					 * TH_W x TH_H, the 1-bit one's place; th8_ok) */
	int th8_ok;
#endif
#endif
};

static struct win *wp_win;

static int wp_bx(int i) { return i ? WP_W - 16 - WBW_SET : 16; }
static int wp_bw(int i) { return i ? WBW_SET : WBW_SAVE; }

/*
 * A part of it drawn again, not all of it (each click, each message, the
 * button pressed and let go: the whole window, three or four times over,
 * slow to watch on the Plus). In the window's own coordinates.
 */
static void wp_part(struct win *w, int x0, int y0, int x1, int y1)
{
	if (!quiet() && !w->tile)
		repaint(R(w->x + x0, w->y + y0, w->x + x1, w->y + y1));
}

static void wp_btn_part(struct win *w, int i)
{
	wp_part(w, wp_bx(i) - 4, WBTN_Y - 4, wp_bx(i) + wp_bw(i) + 4, WBTN_Y + WBTN_H + 4);
}

static void wp_msg_part(struct win *w)
{
	wp_part(w, 0, WMY - 1, w->w, WMY + font_h + 1);
}

static void wp_pat_part(struct win *w)		/* the fat bits and the preview */
{
	wp_part(w, WFX, WFY, WPVX + WPVW, WFY + WPVH);
}

static void wp_pal_part(struct win *w)		/* the swatches */
{
	wp_part(w, WSX - 2, WSY - 2, WSX + WSN * (WSW + WSG) + 2, WSY + WSROWS * (WSW + WSG) + 2);
}

#ifdef WALLPICS
#if defined(COLOR8) && defined(UNIXHD)
static void wp_th8_draw(int x, int y, const u8 *px);
#endif

static void wp_pics_draw(struct win *w, struct wallp *p)
{
	int x0 = w->x, y0 = w->y, i, more = p->n > WLN, lw = WLW - (more ? WSB : 0);

	rect(x0 + WLX, y0 + WLY, WLW, WLH, BLACK);
	for (i = 0; i < WLN && p->top + i < p->n; i++) {
		int k = p->top + i, y = y0 + WLY + 1 + i * WLR, on = k == p->cur, n;
		const char *nm = p->names[k];

		for (n = strlen(nm); n > 1 && text_w(nm, n) > lw - 10; n--)
			;
		if (on)
			fill(x0 + WLX + 1, y, x0 + WLX + lw - (more ? 0 : 1), y + WLR, BLACK);
		{
			char l[32];

			memcpy(l, nm, n);
			l[n] = 0;
			text(x0 + WLX + 5, y + (WLR - font_h) / 2, l, on ? WHITE : BLACK);
		}
	}
	if (more) {			/* (its scroll strip: up, down) */
		int sx = x0 + WLX + WLW - WSB, sy = y0 + WLY, r;

		fill(sx, sy, sx + 1, sy + WLH, BLACK);
		fill(sx, sy + WLH / 2, sx + WSB, sy + WLH / 2 + 1, BLACK);
		for (r = 0; r < 5; r++) {
			fill(sx + 6 - r, sy + 4 + r, sx + 7 + r, sy + 5 + r, BLACK);
			fill(sx + 6 - r, sy + WLH - 5 - r, sx + 7 + r, sy + WLH - 4 - r, BLACK);
		}
	}
	rect(x0 + WTX, y0 + WTY, TH_W + 2, TH_H + 2, BLACK);
#if defined(COLOR8) && defined(UNIXHD)
	if (p->th8_ok && p->cur >= 0)	/* (in color, where the picture has its colors) */
		wp_th8_draw(x0 + WTX + 1, y0 + WTY + 1, p->th8);
	else
#endif
	if (p->th_ok)
		blit(x0 + WTX + 1, y0 + WTY + 1, TH_W, TH_H, p->thumb, P_COPY);
}
#endif

static void wp_draw(struct win *w, struct rect r)
{
	struct wallp *p = w->data;
	int x0 = w->x, y0 = w->y, i, rr, c;
	static const char *const lab[2] = { "Save", "Set Desktop" };

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
#ifdef WALLPICS
	radio(x0 + 16, y0 + 8, !p->mode, wpt(T_PATTERN), 1);
	radio(x0 + 120, y0 + 8, p->mode, wpt(T_PICTURE), 1);
	if (p->mode) {
		wp_pics_draw(w, p);
		goto below;
	}
#else
	text(x0 + 16, y0 + 10, "Pick a pattern, or click in the big one to draw.", BLACK);
#endif
	/* the fat bits */
	rect(x0 + WFX, y0 + WFY, 8 * WC + 1, 8 * WC + 1, BLACK);
	for (rr = 1; rr < 8; rr++) {
		fill(x0 + WFX, y0 + WFY + rr * WC, x0 + WFX + 8 * WC, y0 + WFY + rr * WC + 1, BLACK);
		fill(x0 + WFX + rr * WC, y0 + WFY, x0 + WFX + rr * WC + 1, y0 + WFY + 8 * WC, BLACK);
	}
	for (rr = 0; rr < 8; rr++)
		for (c = 0; c < 8; c++)
#ifdef COLOR8
			if (p->c8)		/* (in color: each pixel's) */
				fill_c(x0 + WFX + 1 + c * WC, y0 + WFY + 1 + rr * WC,
				       x0 + WFX + c * WC + WC, y0 + WFY + rr * WC + WC, p->px8[rr * 8 + c]);
			else
#endif
			if (p->pat[rr] >> (7 - c) & 1)
				fill(x0 + WFX + 1 + c * WC, y0 + WFY + 1 + rr * WC,
				     x0 + WFX + c * WC + WC, y0 + WFY + rr * WC + WC, BLACK);
	/* the preview */
	rect(x0 + WPVX, y0 + WPVY, WPVW, WPVH, BLACK);
	fill_pat = p->pat;
	fill_ox = x0 + WPVX + 1;
	fill_oy = y0 + WPVY + 1;
#ifdef COLOR8
	if (p->c8)
		pat8_box(fill_ox, fill_oy, x0 + WPVX + WPVW - 1, y0 + WPVY + WPVH - 1, p->px8, fill_ox, fill_oy);
	else
#endif
	fill(fill_ox, fill_oy, x0 + WPVX + WPVW - 1, y0 + WPVY + WPVH - 1, PAT);
	/* the palette: the chosen one in a heavier frame */
	for (i = 0; i < NPAT; i++) {
		int x = x0 + WSX + i % WSN * (WSW + WSG), y = y0 + WSY + i / WSN * (WSW + WSG);

		fill_pat = pats[i];
		fill_ox = x + 1;
		fill_oy = y + 1;
		fill(x + 1, y + 1, x + WSW - 1, y + WSW - 1, PAT);
		rect(x, y, WSW, WSW, BLACK);
		if (i == p->sel) {
			rect(x - 1, y - 1, WSW + 2, WSW + 2, BLACK);
			rect(x - 2, y - 2, WSW + 4, WSW + 4, BLACK);
		}
	}
#ifdef COLOR8
	for (i = 0; i < NCPAT; i++) {	/* (the row in color, under them) */
		int x = x0 + WSX + i % WSN * (WSW + WSG), y = y0 + WSY + (2 + i / WSN) * (WSW + WSG);
		u8 px[64];

		cpat_px(&cpats[i], px);
		pat8_box(x + 1, y + 1, x + WSW - 1, y + WSW - 1, px, x + 1, y + 1);
		rect(x, y, WSW, WSW, BLACK);
		if (NPAT + i == p->sel) {
			rect(x - 1, y - 1, WSW + 2, WSW + 2, BLACK);
			rect(x - 2, y - 2, WSW + 4, WSW + 4, BLACK);
		}
	}
#endif
#ifdef WALLPICS
below:
#endif
	text(x0 + 16, y0 + WMY, p->msg, BLACK);
	for (i = 0; i < 2; i++) {
		int x = x0 + wp_bx(i), y = y0 + WBTN_Y, bw = wp_bw(i);

		rbutton(x, y, bw, WBTN_H, lab[i], i, i == p->held, 1);	/* (the desktop's) */
	}
}


static void wp_msg(const char *m)
{
	strncpy(((struct wallp *)wp_win->data)->msg, m, 95);
	wp_msg_part(wp_win);
}

static void wp_pat_msg(struct wallp *p)
{
	int same = !memcmp(p->pat, desk_pat, 8);

#ifdef COLOR8
	same = same && p->c8 == desk_c8 && (!p->c8 || !memcmp(p->px8, desk_pat8, 64));
#endif
	strcpy(p->msg, same ? "This is the current desktop pattern." : "Apply new desktop pattern.");
}


#ifndef WALLPICS
/* Save: on a Mac disk, as NugPrefs:Desktop (made, if it isn't there) --
 * (the Plus set's: with the rest it keeps, prefs_save, wp_apply's) */
static void wp_saved(const char *a, int d)
{
	char m[96];

	unlink("/tmp/.wallpaper");
	if (!wp_win)
		return;
	m[0] = 0;
	if (ok(a)) {
		char n[2] = { '0' + d, 0 };

		hfs_ask(NULL, 0, "f", n, NULL);
		cat(m, sizeof(m), "Saved on the disk \"", dicons[2 + d].name, "\".",
		    (char *)0);
	} else {
		char wy[60];

		cat(m, sizeof(m), "Not saved: ", field(a, 2, wy, sizeof(wy)), (char *)0);
	}
	wp_msg(m);
}

static void wp_save(struct wallp *p)
{
	char loc[80] = "@0", h[17], line[32], *q;
	int d, fd;

	set_desk_pattern(p->pat);
	for (d = 0; d < 2 && !(dicons[2 + d].state == VS_HFS && !dicons[2 + d].locked); d++)
		;
	if (d == 2) {
		wp_msg("To save it, insert a Mac disk.");
		return;
	}
	hex8(p->pat, h);
	q = put_str(put_str(line, "pattern="), h);
	*q++ = '\n';
	fd = open("/tmp/.wallpaper", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || write(fd, line, q - line) != q - line) {
		if (fd >= 0)
			close(fd);
		wp_msg("The RAM disk is full.");
		return;
	}
	close(fd);
	wp_msg("Saving...");
	/* (all at once: hfsd does them in order, before anything asked after,
	 * an eject say) the folder (there already: no matter), the old one
	 * out, the new one in */
	loc[1] = '0' + d;
	cat(loc, sizeof(loc), dicons[2 + d].name, ":NugPrefs", (char *)0);
	hfs_ask(NULL, d, "k", loc, NULL);
	strcat(loc, ":Desktop");
	hfs_ask(NULL, d, "x", loc, NULL);
	hfs_ask(wp_saved, d, "c", "/tmp/.wallpaper", loc);
}
#endif

#ifdef WALLPICS
static void wp_list_part(struct win *w) { wp_part(w, WLX, WLY, WLX + WLW, WLY + WLH); }
static void wp_th_part(struct win *w) { wp_part(w, WTX, WTY, WTX + TH_W + 2, WTY + TH_H + 2); }

/* (a third its size: each 3 by 3's black pixels, 0 to 9, through a 4 by 4
 * ordered dither -- 8 across at a time, 3 bytes of each row) */
static void wp_thumb(struct wallp *p)
{
	const u8 *bayer = (const u8 *)wpt(T_BAYER), *pc3 = (const u8 *)wpt(T_PC3);	/* (each + 1) */
	int x, y, g, j;

	memset(p->thumb, 0, sizeof(p->thumb));
	for (y = 0; y < TH_H; y++) {
		const u8 *r0 = p->img + 3 * y * PIC_STRIDE, *r1 = r0 + PIC_STRIDE, *r2 = r1 + PIC_STRIDE;
		const u8 *bz = bayer + 4 * (y & 3);	/* (+ 1: 18 more, the test's) */

		for (g = 0; 8 * g < TH_W; g++) {
			unsigned long a = (unsigned long)r0[3 * g] << 16 | r0[3 * g + 1] << 8 | r0[3 * g + 2],
				      b = (unsigned long)r1[3 * g] << 16 | r1[3 * g + 1] << 8 | r1[3 * g + 2],
				      c = (unsigned long)r2[3 * g] << 16 | r2[3 * g + 1] << 8 | r2[3 * g + 2];

			for (j = 0; j < 8 && 8 * g + j < TH_W; j++) {
				int sh = 21 - 3 * j, k = pc3[a >> sh & 7] + pc3[b >> sh & 7] + pc3[c >> sh & 7] - 3;

				x = 8 * g + j;
				if (32 * k > 18 * bz[x & 3] - 9)
					p->thumb[y * TH_WW + (x >> 4)] |= 0x8000 >> (x & 15);
			}
		}
	}
}

static void wp_apply(struct wallp *p, int save);

/* (its message: it's the desktop's now, or Set Desktop to use it) */
static void wp_pic_msg(struct wallp *p)
{
	if (p->mode)
		strcpy(p->msg, desk_pic && !strcmp(desk_pic_name, p->names[p->cur]) ? wpt(T_NOW) :
		       wpt(T_USEIT));
}

/* (the chosen one's picture, read -- good, or not: kept for Set Desktop,
 * Save, then done; its preview made from it if it has none) */
static void wp_pic_in(struct wallp *p, int good)
{
	int then = p->then;

	p->then = 0;
	if (good) {
		p->img_ok = 1;
		if (!p->th_ok) {
			wp_thumb(p);
			p->th_ok = 1;
		}
		wp_pic_msg(p);
	} else if (p->mode)
		strcpy(p->msg, p->img ? wpt(T_CANT) : wpt(T_NOMEM));
	wp_th_part(wp_win);
	wp_msg_part(wp_win);
	if (then && p->img_ok)
		wp_apply(p, then == 2);
}

static struct wallp *wp_asked(int ctx)
{
	struct wallp *p = wp_win ? wp_win->data : NULL;

	if (p && ctx == p->want && !p->img)	/* (not: another's been asked for since) */
		p->img = malloc(PIC_BYTES + 4);	/* (+4: the thumb's last bytes read past) */
	return p && ctx == p->want ? p : NULL;
}

static void wp_pic_read(const char *a, int ctx)
{
	struct wallp *p = wp_asked(ctx);

	if (p)
		wp_pic_in(p, ok(a) && p->img && pntg_read(wpt(T_WPSEL), p->img));
	unlink(wpt(T_WPSEL));
}

/* (its bits as they are, mkwallpapers.py's: RAW_AT -- or, not there, the
 * whole document, unpacked) */
static void wp_loc(struct wallp *p, char *loc, int n);

static void wp_raw_read(const char *a, int ctx)
{
	struct wallp *p = wp_asked(ctx);
	int fd = -1, good = 0;
	char loc[100];

	if (p && p->img && ok(a) && (fd = open(wpt(T_WPSEL), O_RDONLY)) >= 0)
		good = read(fd, p->img, PIC_BYTES + 4) == PIC_BYTES + 4 &&
		       !memcmp(p->img + PIC_BYTES, wpt(T_RAW), 4);
	if (fd >= 0)
		close(fd);
	unlink(wpt(T_WPSEL));
	if (!p)
		return;
	if (good || !p->img)
		wp_pic_in(p, good);
	else {
		wp_loc(p, loc, sizeof(loc));
		hfs_ask(wp_pic_read, p->want, "c", loc, wpt(T_WPSEL));
	}
}

/* (where the chosen one is: in loc) */
static void wp_loc(struct wallp *p, char *loc, int n)
{
#ifdef UNIXHD
	loc[0] = 0;
	cat(loc, n, "/hd/Wallpapers/", p->names[p->cur], (char *)0);
#else
	pf_at(loc);
	cat(loc, n, dicons[pf_vol].name, wpt(T_WALLS), p->names[p->cur], (char *)0);
#endif
}

/* (its whole picture asked for: wp_pic_read) */
static void wp_read_all(struct wallp *p)
{
	char loc[100], more[40], *q;
	long n = p->sizes[p->cur];

	wp_loc(p, loc, sizeof(loc));
	if (RAW_AT(n) >= 512) {
		q = put_num(more, RAW_AT(n), 0);
		*q++ = '\t';
		q = put_num(q, PIC_BYTES + 4, 0);
		*q++ = '\t';
		strcpy(q, wpt(T_WPSEL));
		hfs_ask(wp_raw_read, p->want, "g", loc, more);
	} else
		hfs_ask(wp_pic_read, p->want, "c", loc, wpt(T_WPSEL));
}

/* (its preview, read from its file's end: "NUGT", then the rows as thumb
 * has them -- mkwallpapers.py's; none, its whole picture read for one:
 * TH_BYTES) */

static void wp_th_read(const char *a, int ctx)
{
	struct wallp *p;
	char b[TH_BYTES];
	int fd, n = 0;

	if (!wp_win)
		return;
	p = wp_win->data;
	if (ctx != p->want)
		return;
	if (ok(a) && (fd = open(wpt(T_WPSEL), O_RDONLY)) >= 0) {
		n = read(fd, b, TH_BYTES);
		close(fd);
	}
	unlink(wpt(T_WPSEL));
	if (n != TH_BYTES || memcmp(b, wpt(T_MAGIC), 4)) {
		wp_read_all(p);
		return;
	}
	memcpy(p->thumb, b + 4, TH_BYTES - 4);
	p->th_ok = 1;
	wp_pic_msg(p);
	wp_th_part(wp_win);
	wp_msg_part(wp_win);
}

#if defined(COLOR8) && defined(UNIXHD)
/*
 * The preview in color, from the picture's own color pixels (mkwallpapers.py's
 * "NUGC", before its "NUGB" bits, before RAW_AT): every so many of its rows
 * read, its width and height kept in proportion, in the middle on gray. None
 * there (a MacPaint document of the user's): th8_ok 0, the 1-bit one shown.
 */
static void wp_thumb8(struct wallp *p)
{
	char loc[100];
	u8 bh[8], *row = NULL;
	long n = p->sizes[p->cur], at = RAW_AT(n), bat, cat;
	int fd, w, h, cw, ch, dw, dh, ox, oy, x, y;

	p->th8_ok = 0;
	if (at < 520 || (!p->th8 && !(p->th8 = malloc(TH_W * TH_H))))
		return;
	wp_loc(p, loc, sizeof(loc));
	if ((fd = open(loc, O_RDONLY)) < 0)
		return;
	if (pread(fd, bh, 8, at - 8) != 8 || memcmp(bh + 4, "NUGB", 4))
		goto out;
	w = bh[0] << 8 | bh[1], h = bh[2] << 8 | bh[3];
	bat = at - 8 - (long)(w / 8) * h;
	if (w % 8 || bat < 520 || pread(fd, bh, 8, bat - 8) != 8 || memcmp(bh + 4, "NUGC", 4))
		goto out;
	cw = bh[0] << 8 | bh[1], ch = bh[2] << 8 | bh[3];
	cat = bat - 8 - (long)cw * ch;
	if (cw <= 0 || ch <= 0 || cat < 512 || !(row = malloc(cw)))
		goto out;
	dw = TH_W, dh = (long)ch * TH_W / cw;	/* (its proportions: as wide as fits, or as tall) */
	if (dh > TH_H)
		dh = TH_H, dw = (long)cw * TH_H / ch;
	ox = (TH_W - dw) / 2, oy = (TH_H - dh) / 2;
	memset(p->th8, C_SHAD, TH_W * TH_H);
	for (y = 0; y < dh; y++) {
		u8 *d = p->th8 + (y + oy) * TH_W + ox;

		if (pread(fd, row, cw, cat + (long)(y * ch / dh) * cw) != cw)
			goto out;
		for (x = 0; x < dw; x++)
			d[x] = row[x * cw / dw];
	}
	p->th8_ok = 1;
out:
	free(row);
	close(fd);
}

/* (it, drawn: cut to the clip) */
static void wp_th8_draw(int x, int y, const u8 *px)
{
	int r, c0 = max(0, clip.x0 - x), c1 = min(TH_W, min(clip.x1, surf_w) - x);

	for (r = max(0, clip.y0 - y); r < TH_H && y + r < clip.y1; r++)
		if (c1 > c0)
			scr_cpy(fb[(y + r) * stride].p + x + c0, px + r * TH_W + c0, c1 - c0);
}
#endif

static void wp_choose(struct win *w, int k)
{
	struct wallp *p = w->data;
	char loc[100], more[40], *q;

	if (k == p->cur && p->th_ok)
		return;
	p->cur = k;
	p->img_ok = p->th_ok = p->then = 0;
	++p->want;
#if defined(COLOR8) && defined(UNIXHD)
	wp_thumb8(p);			/* (Nugget HD's: read here, at once) */
#endif
	if (k < p->top)
		p->top = k;
	if (k >= p->top + WLN)
		p->top = k - WLN + 1;
	if (p->sizes[k] > 512 + TH_BYTES) {	/* (its preview: from its end, alone) */
		wp_loc(p, loc, sizeof(loc));
		q = put_num(more, p->sizes[k] - TH_BYTES, 0);
		*q++ = '\t';
		q = put_num(q, TH_BYTES, 0);
		*q++ = '\t';
		strcpy(q, wpt(T_WPSEL));
		hfs_ask(wp_th_read, p->want, "g", loc, more);
	} else
		wp_read_all(p);
	strcpy(p->msg, wpt(T_OPEN));
	wp_list_part(w);
	wp_th_part(w);
	wp_msg_part(w);
}

/* (the Wallpapers folder's: each a MacPaint document's name) */
static void wp_listed(const char *a, int ctx)
{
	struct wallp *p;
	char t[8];
	int i, c = 0;

	if (!wp_win)
		return;
	p = wp_win->data;
	if (a[0] == 'e') {
		if (p->n < WPN && !strcmp(field(a, 2, t, sizeof(t)), wpt(T_PNTG))) {
			char sz[12];

			p->sizes[p->n] = atoi_(field(a, 4, sz, sizeof(sz)));
			field(a, 5, p->names[p->n++], 32);
		}
		return;
	}
	p->listed = 2;
	if (!p->n) {
		if (p->mode)
			wp_msg(wpt(T_NOPICS));
		wp_list_part(wp_win);
		return;
	}
	for (i = 0; i < p->n; i++)
		if (!strcmp(p->names[i], desk_pic_name))
			c = i;
	wp_choose(wp_win, c);
}

static void wp_list(struct win *w)
{
	struct wallp *p = w->data;
	char loc[100];

#ifdef UNIXHD
	strcpy(loc, "/hd/Wallpapers");
#else
	if (dicons[pf_vol].state != VS_HFS) {
		p->listed = 2;
		strcpy(p->msg, wpt(T_NOFOLD));
		return;
	}
	pf_at(loc);
	cat(loc, sizeof(loc), dicons[pf_vol].name, wpt(T_WALLS), (char *)0);
	loc[strlen(loc) - 1] = 0;	/* (the folder: no colon after) */
#endif
	p->listed = 1;
	p->n = 0;
	strcpy(p->msg, wpt(T_LOOK));
	hfs_ask(wp_listed, 0, "l", loc, NULL);
}

/* Pattern, or Picture: the window's middle drawn again */
static void wp_mode(struct win *w, int m)
{
	struct wallp *p = w->data;

	if (p->mode == m)
		return;
	p->mode = m;
	if (!m)
		wp_pat_msg(p);
	else if (!p->listed)
		wp_list(w);
	else
		strcpy(p->msg, p->listed == 1 ? wpt(T_LOOK) :
		       !p->n ? wpt(T_NOPICS) :
		       !p->th_ok ? wpt(T_OPEN) : desk_pic && !strcmp(desk_pic_name, p->names[p->cur]) ?
		       wpt(T_NOW) : wpt(T_USEIT));
	wp_part(w, 0, 0, w->w, WBTN_Y - 4);
}

static void wp_scroll(struct win *w, int d)
{
	struct wallp *p = w->data;
	int t = p->top + d;

	if (t > p->n - WLN)
		t = p->n - WLN;
	if (t < 0)
		t = 0;
	if (t != p->top) {
		p->top = t;
		wp_list_part(w);
	}
}

static void wp_pics_click(struct win *w, int x, int y)
{
	struct wallp *p = w->data;
	int i;

	if (x < WLX || x >= WLX + WLW || y < WLY + 1 || y >= WLY + WLH - 1)
		return;
	if (p->n > WLN && x >= WLX + WLW - WSB) {
		wp_scroll(w, y < WLY + WLH / 2 ? -1 : 1);
		return;
	}
	i = p->top + (y - WLY - 1) / WLR;
	if (i < p->n)
		wp_choose(w, i);
}
#endif

/* Set Desktop (save 0), or Save: the pattern or the picture on the
 * desktop -- kept, saved */
#ifndef WALLPICS
static void wp_save(struct wallp *p);
#endif

static void wp_apply(struct wallp *p, int save)
{
#ifdef WALLPICS
	if (p->mode) {
		u8 *c;

		if (!p->img_ok) {	/* (the whole picture: read first, then this) */
			if (p->cur < 0 || p->listed != 2) {
				wp_msg(wpt(T_CHOOSE));
				return;
			}
			if (!p->then) {
				p->then = save ? 2 : 1;
				wp_read_all(p);
			}
			wp_msg(wpt(T_OPEN));
			return;
		}
		if (!(c = malloc(PIC_BYTES + 32))) {
			wp_msg(wpt(T_NOMEM));
			return;
		}
		memcpy(c, p->img, PIC_BYTES);
#ifdef SE30
		/* (a bigger screen: read from the disk -- its own picture for
		 * that screen if it has one, else this one in the middle) */
		if (DESK_BYTES != PIC_BYTES && !pic_pend) {
			free(c);
			desk_pic_load(p->names[p->cur], 0);
		} else
#endif
		set_desk_picture(c, p->names[p->cur]);
	} else
#ifdef COLOR8
	if (p->c8)
		set_desk_pattern8(p->px8, p->pat);
	else
#endif
		set_desk_pattern(p->pat);
	if (save) {		/* (with the rest the desktop keeps: NugPrefs:Desktop) */
#ifdef UNIXHD
		prefs_save();
		wp_msg("Saved on Nugget HD.");
		if (0)
#else
		if (dicons[pf_vol].state != VS_HFS || dicons[pf_vol].locked) {
			wp_msg("To save it, insert a Mac disk.");
			return;
		}
		prefs_save();
#endif
		{
			char m[96], n[2] = { '0' + pf_vol - 2, 0 };

			hfs_ask(NULL, 0, "f", n, NULL);	/* (written out now: the Plus is
							 * often just switched off) */

			m[0] = 0;
			cat(m, sizeof(m), "Saved on the disk \"", dicons[pf_vol].name, "\".", (char *)0);
			wp_msg(m);
		}
		return;
	}
	wp_msg(p->mode ? wpt(T_SET) : "Desktop pattern applied.");
#else
	if (save)
		wp_save(p);
	else {
		set_desk_pattern(p->pat);
		wp_msg("Desktop pattern applied.");
	}
#endif
}

static int wp_fat_at(int x, int y, int *r, int *c)
{
	if (x < WFX + 1 || y < WFY + 1 || x >= WFX + 8 * WC || y >= WFY + 8 * WC)
		return 0;
	*c = (x - WFX - 1) / WC;
	*r = (y - WFY - 1) / WC;
	return 1;
}

static int wp_swatch_at(int x, int y)
{
	int i;

	for (i = 0; i < NPAT; i++) {
		int sx = WSX + i % WSN * (WSW + WSG), sy = WSY + i / WSN * (WSW + WSG);

		if (x >= sx && x < sx + WSW && y >= sy && y < sy + WSW)
			return i;
	}
#ifdef COLOR8
	for (i = 0; i < NCPAT; i++) {
		int sx = WSX + i % WSN * (WSW + WSG), sy = WSY + (2 + i / WSN) * (WSW + WSG);

		if (x >= sx && x < sx + WSW && y >= sy && y < sy + WSW)
			return NPAT + i;
	}
#endif
	return -1;
}

static int wp_btn_at(int x, int y)
{
	int i;

	for (i = 0; i < 2; i++)
		if (x >= wp_bx(i) && x < wp_bx(i) + wp_bw(i) && y >= WBTN_Y && y < WBTN_Y + WBTN_H)
			return i;
	return -1;
}

static void wp_set_bit(struct win *w, int r, int c, int v)
{
	struct wallp *p = w->data;
	u8 m = 0x80 >> c;

#ifdef COLOR8
	if (p->c8) {			/* (drawn in: in black and white, its likeness) */
		p->c8 = 0;
		wp_pat_part(w);
	}
#endif
	if (((p->pat[r] & m) != 0) == v)
		return;
	p->pat[r] ^= m;
	wp_pat_msg(p);
	wp_part(w, WFX + c * WC, WFY + r * WC, WFX + (c + 1) * WC + 1, WFY + (r + 1) * WC + 1);
	wp_part(w, WPVX, WPVY, WPVX + WPVW, WPVY + WPVH);
	wp_msg_part(w);
	if (p->sel >= 0) {		/* (no swatch chosen now) */
		p->sel = -1;
		wp_pal_part(w);
	}
}

static void wp_click(struct win *w, int x, int y, int dbl)
{
	struct wallp *p = w->data;
	int r, c, i;

#ifdef WALLPICS
	if (y >= 8 && y < 22 && x >= 16 && x < 106) {
		wp_mode(w, 0);
		return;
	}
	if (y >= 8 && y < 22 && x >= 120 && x < 210) {
		wp_mode(w, 1);
		return;
	}
	if (p->mode) {
		if ((p->held = wp_btn_at(x, y)) >= 0)
			wp_btn_part(w, p->held);
		else
			wp_pics_click(w, x, y);
		return;
	}
#endif
	if (wp_fat_at(x, y, &r, &c)) {
		p->paint = !(p->pat[r] >> (7 - c) & 1);
		wp_set_bit(w, r, c, p->paint);
	} else if ((i = wp_swatch_at(x, y)) >= 0) {
		p->sel = i;
#ifdef COLOR8
		p->c8 = i >= NPAT;
		if (p->c8) {
			memcpy(p->pat, cpats[i - NPAT].a, 8);
			cpat_px(&cpats[i - NPAT], p->px8);
		} else
#endif
		memcpy(p->pat, pats[i], 8);
		wp_pat_msg(p);
		wp_pat_part(w);
		wp_pal_part(w);
		wp_msg_part(w);
	} else if ((p->held = wp_btn_at(x, y)) >= 0)
		wp_btn_part(w, p->held);
}

/* the button held: a drag in the fat bits paints */
static void wp_tick(struct win *w)
{
	struct wallp *p = w->data;
	int r, c;

	if (p->paint < 0)
		return;
	if (!button) {
		p->paint = -1;
		return;
	}
	if (wp_fat_at(mx - w->x, my - w->y, &r, &c))
		wp_set_bit(w, r, c, p->paint);
}

static void wp_up(struct win *w, int x, int y)
{
	struct wallp *p = w->data;
	int b = p->held;

	p->paint = -1;
	if (b < 0)
		return;
	p->held = -1;
	wp_btn_part(w, b);
	if (wp_btn_at(x - w->x, y - w->y) != b)
		return;
	wp_apply(p, b == 0);
}

static void wp_key(struct win *w, const char *k, int n)
{
	struct wallp *p = w->data;

#ifdef WALLPICS
	if (p->mode && p->n) {		/* (Up, Down -- W, S on the Plus's keyboard: the
					 * one before, the next) */
		int d = n == 3 && k[0] == 033 && k[1] == '[' ? (k[2] == 'A' ? -1 : k[2] == 'B' ? 1 : 0) :
			n == 1 && (k[0] == 'w' || k[0] == 'W') ? -1 : n == 1 && (k[0] == 's' || k[0] == 'S') ? 1 : 0;

		if (d) {
			if (p->cur + d >= 0 && p->cur + d < p->n)
				wp_choose(w, p->cur + d);
			return;
		}
	}
#endif
	if (n != 1)
		return;
	if (k[0] == '\r' || k[0] == '\n')
		wp_apply(p, 0);
	else if (k[0] == 033 || k[0] == 'W' - '@' || k[0] == 'Q' - '@')
		win_close(w);
}

static void wp_close(struct win *w)
{
#ifdef WALLPICS
	free(((struct wallp *)w->data)->img);
#if defined(COLOR8) && defined(UNIXHD)
	free(((struct wallp *)w->data)->th8);
#endif
#endif
	free(w->data);
	wp_win = NULL;
}

static const struct win_ops wp_ops = { wp_draw, wp_key, wp_close, wp_click, wp_tick, NULL, wp_up,
	.app = "Wallpaper" };

static void wallpaper(void)
{
	struct wallp *p;
	struct win *w;
	int i;

	if (wp_win) {
		if (wp_win->tile)
			restore_tile(wp_win);
		else
			win_raise(wp_win);
		return;
	}
	p = calloc(1, sizeof(*p));
	w = new_win(WP_W, WP_H, "Wallpaper", &wp_ops);
	if (!p || !w) {
		free(p);
		free(w);
		return;
	}
	p->held = p->paint = -1;
	memcpy(p->pat, desk_pat, 8);
	p->sel = -1;
	for (i = 0; i < NPAT; i++)
		if (!memcmp(p->pat, pats[i], 8))
			p->sel = i;
#ifdef COLOR8
	if (desk_c8) {			/* (the desktop's in color: it, and its swatch) */
		p->c8 = 1;
		memcpy(p->px8, desk_pat8, 64);
		p->sel = -1;
		for (i = 0; i < NCPAT; i++) {
			u8 px[64];

			cpat_px(&cpats[i], px);
			if (!memcmp(px, desk_pat8, 64))
				p->sel = NPAT + i;
		}
	}
#endif
	strcpy(p->msg, "This is the current desktop pattern.");
	w->data = p;
	wp_win = w;
#ifdef WALLPICS
	p->cur = -1;
	if (desk_pic) {			/* (a picture on the desktop: the pictures first) */
		p->mode = 1;
		wp_list(w);
	}
#endif
	center_new(w);
	win_add(w);
}



#endif

#if defined(EDITOR) && !defined(MMUMAC)	/* (the 68030 and 68040 Macs': nugnet.inc) */
/* ---- Network: the network settings (desktop/network.c's) ---- */

/*
 * Ethernet (the EN/SC or a DaynaPORT) or the serial port (SLIP: net-up): an address, the
 * router (SLIP: the other end) and a name server, and for SLIP its speed.
 * Connect, Disconnect, and Save: onto a Mac floppy, "NugPrefs:Network".
 * A floppy with them, put in while nothing's connected, connects as they
 * say (once a session). What's connected is read from the interfaces
 * themselves (eth0, sl0), the routing table and /tmp/resolv.conf.
 */
#define NW_W	300
#define NW_H	206
#define NFX	112		/* the fields' left */
#define NFW	150
#define NFLD_H	18
#define NBTN_W	84
#define NBTN_H	20
#define NBTN_Y	(NW_H - 30)

enum { ETH, SLIP };
enum { F_ADDR, F_ROUTER, F_DNS, NF };
static const int nw_fy[NF] = { 42, 66, 90 };
enum { NB_SAVE, NB_DISC, NB_CONN, NNB };
static const int nw_bx[NNB] = { 12, NW_W - 12 - 2 * NBTN_W - 12, NW_W - 12 - NBTN_W };
static const char *const nw_blab[NNB] = { "Save", "Disconnect", "Connect" };

static struct {
	int type, speed, focus, held, tried, busy;
	char fld[2][NF][16];
	char msg[96];
} NW = { ETH, 9600, F_ADDR, -1 };

static struct win *nw_win;
static int nw_sock = -1;

/* the field in focus's editing (nugfield.h), bound to it */
static struct nf nwf;
static int nw_drag;		/* a selection being dragged in it */

static struct nf *nw_nf(void)
{
	char *f = NW.fld[NW.type][NW.focus];

	if (nwf.s != f || nwf.len != (int)strlen(f))
		nf_init(&nwf, f, sizeof(NW.fld[0][0]));
	return &nwf;
}

/* what was last shown (nw_show): only what's changed since drawn again */
static struct {
	int valid, type, speed, focus, held;
	char fld[NF][16], msg[96];
} nw_was;

static void nw_part(struct win *w, int x0, int y0, int x1, int y1);
static void nw_field_part(struct win *w, int i);

static void nw_mark(void)
{
	nw_was.valid = 1;
	nw_was.type = NW.type;
	nw_was.speed = NW.speed;
	nw_was.focus = NW.focus;
	nw_was.held = NW.held;
	memcpy(nw_was.fld, NW.fld[NW.type], sizeof(nw_was.fld));
	memcpy(nw_was.msg, NW.msg, sizeof(nw_was.msg));
}

/*
 * The window brought up to date: the parts that changed (a field, the
 * speed, the message, a button), not all of it -- opened, it was drawn
 * again as the settings came from the disk, and again as it connected.
 */
static void nw_show(void)
{
	struct win *w = nw_win;
	int i;

	if (!w)
		return;
	if (!nw_was.valid || nw_was.type != NW.type) {
		win_redraw(w);
		nw_mark();
		return;
	}
	for (i = 0; i < NF; i++)
		if (strcmp(nw_was.fld[i], NW.fld[NW.type][i]) ||
		    (nw_was.focus != NW.focus && (i == nw_was.focus || i == NW.focus)))
			nw_field_part(w, i);
	if (nw_was.speed != NW.speed && NW.type == SLIP)
		nw_part(w, NFX - 2, 112, NFX + 166, 132);
	if (strcmp(nw_was.msg, NW.msg))
		nw_part(w, 12, 136, NW_W - 12, NBTN_Y - 4);
	if (nw_was.held != NW.held)
		for (i = 0; i < NNB; i++)
			if (i == nw_was.held || i == NW.held)
				nw_part(w, nw_bx[i] - 4, NBTN_Y - 4, nw_bx[i] + NBTN_W + 4,
					NBTN_Y + NBTN_H + 4);
	nw_mark();
}

static int if_up(const char *name, char *addr, char *peer)
{
	struct ifreq r;

	if (nw_sock < 0 && (nw_sock = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		return 0;
	memset(&r, 0, sizeof(r));
	strncpy(r.ifr_name, name, IFNAMSIZ - 1);
	if (ioctl(nw_sock, SIOCGIFFLAGS, &r) < 0 || !(r.ifr_flags & IFF_UP))
		return 0;
	if (addr && ioctl(nw_sock, SIOCGIFADDR, &r) == 0)
		strcpy(addr, inet_ntoa(((struct sockaddr_in *)&r.ifr_addr)->sin_addr));
	if (peer && ioctl(nw_sock, SIOCGIFDSTADDR, &r) == 0)
		strcpy(peer, inet_ntoa(((struct sockaddr_in *)&r.ifr_dstaddr)->sin_addr));
	return 1;
}

static int net_up(void)
{
	return if_up("eth0", NULL, NULL) || if_up("sl0", NULL, NULL);
}

/* the default route's gateway, from /proc/net/route (in hex) */
static void router(char *out)
{
	char *p = slurp("/proc/net/route"), *l;

	for (l = p; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
		unsigned long dst, gw;
		char *t = strchr(l, '\t');

		if (!t)
			continue;
		dst = hexnum_s(&t);
		gw = hexnum_s(&t);
		if (!dst && gw) {
			struct in_addr a;

			a.s_addr = gw;
			strcpy(out, inet_ntoa(a));
			return;
		}
	}
}

static void name_server(char *out)
{
	char *p = strstr(slurp("/tmp/resolv.conf"), "nameserver ");
	int n;

	if (!p)
		return;
	p += 11;
	n = strcspn(p, " \t\r\n");
	if (n > 15)
		n = 15;
	memcpy(out, p, n);
	out[n] = 0;
}

/* which is connected (ETH, SLIP), -1 none; its settings into the fields */
static int live(int fill_)
{
	char a[16] = "", p[16] = "", r[16] = "", d[16] = "";
	int t = if_up("eth0", a, NULL) ? ETH : if_up("sl0", a, p) ? SLIP : -1;

	if (t < 0 || !fill_)
		return t;
	router(r);
	name_server(d);
	strcpy(NW.fld[t][F_ADDR], a);
	strcpy(NW.fld[t][F_ROUTER], t == SLIP && p[0] ? p : r);
	strcpy(NW.fld[t][F_DNS], d);
	NW.type = t;
	return t;
}

static void say_live(void)
{
	char a[16] = "";
	int t = if_up("eth0", a, NULL) ? ETH : if_up("sl0", a, NULL) ? SLIP : -1;

	NW.msg[0] = 0;
	if (t < 0)
		cat(NW.msg, sizeof(NW.msg), "Not connected.", (char *)0);
	else
		cat(NW.msg, sizeof(NW.msg), "Connected by ", t == ETH ? "Ethernet" : "the serial port",
		    ", as ", a, ".", (char *)0);
}

/* the saved settings, a line each ("eth.address=...") */
static void nw_lines(char *b)
{
	static const char *const key[2][NF] = {
		{ "eth.address=", "eth.router=", "eth.dns=" },
		{ "slip.address=", "slip.peer=", "slip.dns=" } };
	char *l, *e;
	int t, i;

	for (l = b; *l; l = e) {
		e = l + strcspn(l, "\r\n");
		if (*e)
			*e++ = 0;
		if (!strcmp(l, "type=slip"))
			NW.type = SLIP;
		else if (!strcmp(l, "type=ethernet"))
			NW.type = ETH;
		else if (!strncmp(l, "slip.speed=", 11))
			NW.speed = !strcmp(l + 11, "19200") ? 19200 : 9600;
		for (t = 0; t < 2; t++)
			for (i = 0; i < NF; i++)
				if (!strncmp(l, key[t][i], strlen(key[t][i]))) {
					strncpy(NW.fld[t][i], l + strlen(key[t][i]), 15);
					NW.fld[t][i][15] = 0;
				}
	}
}

/* ---- connecting ---- */

static int set_flags(const char *ifn, int up)
{
	struct ifreq r;

	if (nw_sock < 0 && (nw_sock = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		return -1;
	memset(&r, 0, sizeof(r));
	strncpy(r.ifr_name, ifn, IFNAMSIZ - 1);
	if (ioctl(nw_sock, SIOCGIFFLAGS, &r) < 0)
		return -1;
	if (up)
		r.ifr_flags |= IFF_UP | IFF_RUNNING;
	else
		r.ifr_flags &= ~IFF_UP;
	return ioctl(nw_sock, SIOCSIFFLAGS, &r);
}

static int set_addr(const char *ifn, int req, const char *a)
{
	struct ifreq r;
	struct sockaddr_in *sin = (struct sockaddr_in *)&r.ifr_addr;

	memset(&r, 0, sizeof(r));
	strncpy(r.ifr_name, ifn, IFNAMSIZ - 1);
	sin->sin_family = AF_INET;
	inet_aton(a, &sin->sin_addr);
	return ioctl(nw_sock, req, &r);
}

static int default_route(const char *gw)
{
	struct rtentry rt;
	struct sockaddr_in *sin;

	memset(&rt, 0, sizeof(rt));
	sin = (struct sockaddr_in *)&rt.rt_dst;
	sin->sin_family = AF_INET;
	sin = (struct sockaddr_in *)&rt.rt_genmask;
	sin->sin_family = AF_INET;
	ioctl(nw_sock, SIOCDELRT, &rt);
	if (!gw)
		return 0;
	sin = (struct sockaddr_in *)&rt.rt_gateway;
	sin->sin_family = AF_INET;
	inet_aton(gw, &sin->sin_addr);
	rt.rt_flags = RTF_UP | RTF_GATEWAY;
	return ioctl(nw_sock, SIOCADDRT, &rt);
}

/* slattach (SLIP's: net-up's) stopped, which takes sl0 away */
static void stop_slattach(void)
{
	DIR *d = opendir("/proc");
	struct dirent *de;

	if (!d)
		return;
	while ((de = readdir(d))) {
		char path[32], *p;

		if (de->d_name[0] < '1' || de->d_name[0] > '9')
			continue;
		p = put_str(path, "/proc/");
		p = put_str(p, de->d_name);
		put_str(p, "/comm");
		if (!strncmp(slurp(path), "slattach", 8)) {
			p = de->d_name;
			kill((pid_t)pnum(&p), SIGTERM);
		}
	}
	closedir(d);
}

static void disconnect(void)
{
	if (if_up("eth0", NULL, NULL)) {
		default_route(NULL);
		set_flags("eth0", 0);
	}
	if (if_up("sl0", NULL, NULL)) {
		stop_slattach();
		set_flags("sl0", 0);
	}
}

static void write_resolv(const char *d)
{
	char l[40], *p = put_str(put_str(l, "nameserver "), d);
	int fd = open("/tmp/resolv.conf", O_WRONLY | O_CREAT | O_TRUNC, 0644);

	*p++ = '\n';
	if (fd >= 0) {
		write(fd, l, p - l);
		close(fd);
	}
}

static int eth_up(const char *a, const char *r, const char *d)
{
	char gw[16], *dot;

	set_addr("lo", SIOCSIFADDR, "127.0.0.1");
	set_flags("lo", 1);
	if (set_addr("eth0", SIOCSIFADDR, a) < 0) {
		strcpy(NW.msg, "No Ethernet: is the SCSI adapter on and connected?");
		return -1;
	}
	set_addr("eth0", SIOCSIFNETMASK, "255.255.255.0");
	set_flags("eth0", 1);
	strcpy(gw, r[0] ? r : a);
	if (!r[0] && (dot = strrchr(gw, '.')))
		strcpy(dot, ".1");
	if (default_route(gw) < 0) {
		NW.msg[0] = 0;
		cat(NW.msg, sizeof(NW.msg), "The router ", gw, " couldn't be set.", (char *)0);
		return -1;
	}
	write_resolv(d[0] ? d : gw);
	return 0;
}

/* (four numbers, 0 to 255, dots between: inet_aton took "10.2" too, as
 * 10.0.0.2 -- not what was meant) */
static int valid(const char *s)
{
	int i, n, digits;

	for (i = 0; i < 4; i++) {
		for (n = digits = 0; *s >= '0' && *s <= '9'; s++, digits++)
			if ((n = n * 10 + (*s - '0')) > 255 || digits == 3)
				return 0;
		if (!digits || *s != (i < 3 ? '.' : 0))
			return 0;
		if (i < 3)
			s++;
	}
	return 1;
}

/* net-up done (SLIP): its last line said */
static void slip_done(int ok_)
{
	char *p = slurp("/tmp/.network"), *l = NULL;

	NW.busy = 0;
	for (; *p; p += strcspn(p, "\n"), p += *p == '\n')
		if (*p > ' ')
			l = p;
	if (l) {
		int n = strcspn(l, "\n");

		if (n > 95)
			n = 95;
		memcpy(NW.msg, l, n);
		NW.msg[n] = 0;
	}
	unlink("/tmp/.network");
	if (ok_) {
		if (NW.fld[SLIP][F_DNS][0])
			write_resolv(NW.fld[SLIP][F_DNS]);
		say_live();
	}
	nw_show();
}

static void connect_(void)
{
	char cmd[120], k[8], *a = NW.fld[NW.type][F_ADDR], *r = NW.fld[NW.type][F_ROUTER],
	     *d = NW.fld[NW.type][F_DNS];

	if ((a[0] && !valid(a)) || (r[0] && !valid(r)) || (d[0] && !valid(d))) {
		strcpy(NW.msg, "Invalid address.");	/* (one typed, not one) */
		return;
	}
	if (!a[0] || (NW.type == SLIP && r[0] == 0)) {	/* (none yet: what's wanted) */
		strcpy(NW.msg, NW.type == SLIP ? "Give an address and the other end's, as 10.0.2.15." :
		       "Give an address, as 192.168.1.250.");
		return;
	}
	disconnect();
	if (NW.type == ETH) {
		if (eth_up(a, r, d) == 0)
			say_live();
		return;
	}
	/* SLIP: net-up (slattach stays running), a job */
	put_num(k, NW.speed, 0);
	cmd[0] = 0;
	cat(cmd, sizeof(cmd), "net-up ", k, " ", a, " ", r, " >/tmp/.network 2>&1", (char *)0);
	strcpy(NW.msg, "Connecting...");
	NW.busy = 1;
	if (job_run(slip_done, "/bin/sh", "-c", cmd, NULL) < 0) {
		NW.busy = 0;
		strcpy(NW.msg, "It couldn't be started.");
	}
}

/* ---- the saved settings, on a Mac floppy ---- */

static int nw_floppy(void)
{
	int d;

#ifdef UNIXHD
	return 0;		/* (Nugget HD's NugPrefs: always there) */
#endif

	for (d = 0; d < 2; d++)
		if (dicons[2 + d].state == VS_HFS)
			return d;
	return -1;
}

static void nw_loaded(const char *a, int win)
{
	char *b;

	if (ok(a) && (b = strdup(slurp("/tmp/.netprefs")))) {
		nw_lines(b);
		free(b);
		if (win)
			say_live();
		else if (!net_up() && !NW.tried) {	/* put in: connected as they say */
			NW.tried = 1;
			connect_();
		}
	} else if (win)
		strcpy(NW.msg, live(0) < 0 ? "No network settings saved on the disk." : NW.msg);
	unlink("/tmp/.netprefs");
	nw_show();
}

static void nw_load(int d, int win)
{
	char loc[80] = "@0";

#ifdef UNIXHD
	strcpy(loc, "/hd/NugPrefs/Network");
#else
	loc[1] = '0' + d;
	cat(loc, sizeof(loc), dicons[2 + d].name, ":NugPrefs:Network", (char *)0);
#endif
	unlink("/tmp/.netprefs");
	hfs_ask(nw_loaded, win, "c", loc, "/tmp/.netprefs");
}

static void nw_saved(const char *a, int d)
{
	char wy[60];

	unlink("/tmp/.netsave");
	NW.msg[0] = 0;
	if (ok(a)) {
#ifdef UNIXHD
		strcpy(NW.msg, "Saved on Nugget HD.");
		(void)d;
#else
		char n[2] = { '0' + d, 0 };

		hfs_ask(NULL, 0, "f", n, NULL);
		cat(NW.msg, sizeof(NW.msg), "Saved on the disk \"", dicons[2 + d].name, "\".", (char *)0);
#endif
	} else
		cat(NW.msg, sizeof(NW.msg), "Not saved: ", field(a, 2, wy, sizeof(wy)), (char *)0);
	nw_show();
}

static void nw_save(void)
{
	char b[300], k[8], loc[80] = "@0";
	int d = nw_floppy(), fd, n;

#ifdef UNIXHD
	if (0) {
#else
	if (d < 0 || dicons[2 + d].locked) {
#endif
		strcpy(NW.msg, "To save, insert a Mac disk.");
		return;
	}
	put_num(k, NW.speed, 0);
	b[0] = 0;
	cat(b, sizeof(b), "type=", NW.type == ETH ? "ethernet" : "slip",
	    "\neth.address=", NW.fld[ETH][0], "\neth.router=", NW.fld[ETH][1], "\neth.dns=", NW.fld[ETH][2],
	    "\nslip.address=", NW.fld[SLIP][0], "\nslip.peer=", NW.fld[SLIP][1],
	    "\nslip.dns=", NW.fld[SLIP][2], "\nslip.speed=", k, "\n", (char *)0);
	n = strlen(b);
	fd = open("/tmp/.netsave", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || write(fd, b, n) != n) {
		if (fd >= 0)
			close(fd);
		strcpy(NW.msg, "The RAM disk is full.");
		return;
	}
	close(fd);
	strcpy(NW.msg, "Saving on the disk...");
#ifdef UNIXHD
	strcpy(loc, "/hd/NugPrefs");
	hfs_ask(NULL, d, "k", loc, NULL);
	strcat(loc, "/Network");
#else
	loc[1] = '0' + d;
	cat(loc, sizeof(loc), dicons[2 + d].name, ":NugPrefs", (char *)0);
	hfs_ask(NULL, d, "k", loc, NULL);
	strcat(loc, ":Network");
#endif
	hfs_ask(NULL, d, "x", loc, NULL);
	hfs_ask(nw_saved, d, "c", "/tmp/.netsave", loc);
}

/* ---- the window ---- */

static const u16 nw_ring[11] = { 0x1F00, 0x6080, 0x4040, 0x8020, 0x8020, 0x8020, 0x8020, 0x8020,
				 0x4040, 0x6080, 0x1F00 };
static const u16 nw_dot[11] = { 0, 0, 0x0E00, 0x1F00, 0x3F80, 0x3F80, 0x3F80, 0x1F00, 0x0E00, 0, 0 };

static void nw_radio(int x, int y, int on, const char *label)
{
	blit(x, y + 1, 11, 11, nw_ring, P_SET);
	if (on)
		blit(x, y + 1, 11, 11, nw_dot, P_SET);
	text(x + 16, y, label, BLACK);
}

static void nw_draw(struct win *w, struct rect r)
{
	static const char *const lab[2][NF] = {
		{ "Address:", "Router:", "Name server:" },
		{ "Address:", "Other end:", "Name server:" } };
	int i, x0 = w->x, y0 = w->y;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	text(x0 + 12, y0 + 12, "Connect by:", BLACK);
	nw_radio(x0 + NFX, y0 + 12, NW.type == ETH, "Ethernet");
	nw_radio(x0 + NFX + 84, y0 + 12, NW.type == SLIP, "Serial (SLIP)");
	for (i = 0; i < NF; i++) {
		int y = y0 + nw_fy[i];

		text(x0 + 12, y + 2, lab[NW.type][i], BLACK);
		rect(x0 + NFX, y, NFW, NFLD_H, BLACK);
		if (i == NW.focus)		/* (its selection, or the caret) */
			tbox_draw(nw_nf(), x0 + NFX + 4, y + 2, NFW - 8, 1);
		else
			text(x0 + NFX + 4, y + 2, NW.fld[NW.type][i], BLACK);
	}
	if (NW.type == SLIP) {
		text(x0 + 12, y0 + 116, "Speed:", BLACK);
		nw_radio(x0 + NFX, y0 + 116, NW.speed == 9600, "9600");
		nw_radio(x0 + NFX + 84, y0 + 116, NW.speed == 19200, "19200");
	}
	fill(x0 + 12, y0 + 134, x0 + NW_W - 12, y0 + 135, BLACK);
	text(x0 + 12, y0 + 140, NW.msg, BLACK);
	for (i = 0; i < NNB; i++) {
		int x = x0 + nw_bx[i], y = y0 + NBTN_Y;

		/* (the desktop's buttons: Platinum's on a color screen) */
		rbutton(x, y, NBTN_W, NBTN_H, nw_blab[i], i == NB_CONN, i == NW.held, 1);
	}
}

static int nw_in(int x, int y, int bx, int by, int bw, int bh)
{
	return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void nw_act(int b)
{
	if (NW.busy)
		return;
	if (b == NB_SAVE)
		nw_save();
	else if (b == NB_DISC) {
		disconnect();
		say_live();
	} else
		connect_();
	nw_show();
	tray_check();
}

/*
 * A part of it drawn again (a field, a button), not all of it: each click
 * in a field and each key typed redrew the whole window, slow and
 * distracting on the Plus. In the window's own coordinates.
 */
static void nw_part(struct win *w, int x0, int y0, int x1, int y1)
{
	if (!quiet() && !w->tile)
		repaint(R(w->x + x0, w->y + y0, w->x + x1, w->y + y1));
}

static void nw_field_part(struct win *w, int i)
{
	nw_part(w, NFX - 2, nw_fy[i] - 2, NFX + NFW + 2, nw_fy[i] + NFLD_H + 2);
}

static void nw_click(struct win *w, int x, int y, int dbl)
{
	int i, was = NW.focus;

	if (nw_in(x, y, NFX, 10, 80, 16) || nw_in(x, y, NFX + 84, 10, 110, 16)) {
		NW.type = nw_in(x, y, NFX, 10, 80, 16) ? ETH : SLIP;
		win_redraw(w);		/* (its fields change: all of it) */
	} else if (NW.type == SLIP && nw_in(x, y, NFX, 114, 80, 16)) {
		NW.speed = 9600;
		nw_part(w, NFX - 2, 112, NFX + 166, 132);
	} else if (NW.type == SLIP && nw_in(x, y, NFX + 84, 114, 80, 16)) {
		NW.speed = 19200;
		nw_part(w, NFX - 2, 112, NFX + 166, 132);
	} else {
		for (i = 0; i < NF; i++)
			if (nw_in(x, y, NFX, nw_fy[i], NFW, NFLD_H)) {
				NW.focus = i;	/* (a selection in it, dragged on) */
				tbox_down(nw_nf(), w->x + NFX + 4, w->x + x, w->y + y);
				nw_drag = 1;
				nw_field_part(w, i);
			}
		if (NW.focus != was)
			nw_field_part(w, was);
		for (i = 0; i < NNB; i++)
			if (nw_in(x, y, nw_bx[i], NBTN_Y, NBTN_W, NBTN_H)) {
				NW.held = i;
				nw_part(w, nw_bx[i] - 4, NBTN_Y - 4, nw_bx[i] + NBTN_W + 4,
					NBTN_Y + NBTN_H + 4);
			}
	}
}

/* (a selection dragged in a field) */
static void nw_tick(struct win *w)
{
	if (!nw_drag)
		return;
	if (!button)
		nw_drag = 0;
	else if (nf_drag(nw_nf(), tbox_index(nw_nf(), mx - w->x - NFX - 4)))
		nw_field_part(w, NW.focus);
}

static void nw_up(struct win *w, int x, int y)
{
	int b = NW.held;

	nw_drag = 0;
	if (b < 0)
		return;
	NW.held = -1;
	nw_part(w, nw_bx[b] - 4, NBTN_Y - 4, nw_bx[b] + NBTN_W + 4, NBTN_Y + NBTN_H + 4);
	if (nw_in(x - w->x, y - w->y, nw_bx[b], NBTN_Y, NBTN_W, NBTN_H))
		nw_act(b);
}

static void nw_key(struct win *w, const char *k, int n)
{
	struct nf *t = nw_nf();
	int ch = (u8)k[0], x0, x1, i, used;

	if (ch == 'W' - '@' || ch == 'Q' - '@') {
		win_close(w);
		return;
	}
	if (ch == 'C' - '@' || ch == 'X' - '@') {	/* the selection, or the field's address */
		if (nf_sel(t, &x0, &x1) && ch == 'X' - '@')
			nf_cut(t);
		else if (x1 > x0)
			nf_copy(t);
		else {
			int fd = open("/tmp/.clipboard", O_WRONLY | O_CREAT | O_TRUNC, 0644);

			if (fd >= 0) {
				x0 = write(fd, t->s, t->len) == t->len;
				close(fd);
			}
		}
	} else if (ch == 'V' - '@') {		/* an address in: its digits and dots */
		char *p = slurp("/tmp/.clipboard"), a[16];
		int m = 0;

		for (; *p && m < 15; p++)
			if ((*p >= '0' && *p <= '9') || *p == '.')
				a[m++] = *p;
			else if (m)
				break;
		if (m)
			nf_insert(t, a, m);
	} else if (ch == '\r' || ch == '\n') {
		nw_act(NB_CONN);
		return;
	} else if (ch == '\t') {
		int was = NW.focus;

		NW.focus = (NW.focus + (shift_state() & 1 ? NF - 1 : 1)) % NF;	/* (Shift-Tab: back) */
		nf_all(nw_nf());
		nw_field_part(w, was);	/* (the one left: after, drawn as not the
					 * focus -- before, its caret was drawn
					 * again, and stayed) */
	} else
		for (i = 0; i < n; i += used ? used : 1) {	/* (an address: digits, dots) */
			ch = (u8)k[i];
			used = 1;
			if (ch >= ' ' && ch != 127 && !((ch >= '0' && ch <= '9') || ch == '.'))
				continue;
			nf_key(t, k + i, n - i, &used);
		}
	nw_field_part(w, NW.focus);	/* (only the field typed in) */
}

static void nw_close(struct win *w)
{
	nw_win = NULL;
}

static const struct win_ops nw_ops = { nw_draw, nw_key, nw_close, nw_click, nw_tick, NULL, nw_up,
	.app = "Network" };

/* the menu bar's network icon, every 2 s: drawn again if it's changed */
static void tray_check(void)
{
	static long long at;
	int on;

	if (loop_ms - at < 2000 && tray_shown >= 0)
		return;
	at = loop_ms;
	on = net_up();
	if (on != tray_shown) {
		tray_shown = on;
		repaint(R(TRAY_X, 0, TRAY_X + TRAY_W, MBH - 1));
	}
#ifdef SND_PANEL
	sntp_check(on);			/* (the clock from a time server, when it's time) */
#endif
}

static void network(void)
{
	struct win *w;
	int d;

	if (nw_win) {
		if (nw_win->tile)
			restore_tile(nw_win);
		else
			win_raise(nw_win);
		return;
	}
	w = new_win(NW_W, NW_H, "Network", &nw_ops);
	if (!w)
		return;
	nw_win = w;
	NW.held = -1;
	/* what's connected now, else what's saved */
	if (live(1) >= 0)
		say_live();
	else if ((d = nw_floppy()) >= 0) {
		strcpy(NW.msg, "Reading the settings from the disk...");
		nw_load(d, 1);
	} else
		strcpy(NW.msg, "Not connected.");
	center_new(w);
	win_add(w);
	nw_mark();		/* (as drawn) */
}
#elif defined(EDITOR)
#include "nugnet.inc"	/* (the 68030 and 68040 Macs' Network: each interface its own) */
#endif


#ifdef SETWIN
/* ---- Settings, as System Settings ----
 *
 * The color desktop's Settings: its pages listed at the left, each with its
 * icon; the one chosen at the right -- each page drawn and run as it was a
 * window of its own, by its own win_ops, on sw_pane: a window record of the
 * page's place in this one (its data its own). General (the date and time,
 * the sound, the processor), Appearance (the windows, the menu bar), Dock,
 * Display, Network. A page asked for while one's own code is running (its
 * Network... button) is gone to when that's done.
 */
#define SW_SB	140		/* the list's width */
#define SW_IH	26		/* an item's height */
#define SW_IY	10		/* the first's top */
#define SW_PW	AP_W		/* the widest page's */

static struct win *sw_win;
static struct win sw_pane;
static int sw_page = -1, sw_next = -1, sw_next_tab, sw_calling;
static const char *const sw_names[PG_N] = { "General", "Appearance", "Dock", "Display", "Network" };
static const u16 sw_glyph[PG_N][12] = {
	{ 0x0F00, 0x2940, 0x7FE0, 0x39C0, 0xF0F0, 0xE070, 0xE070, 0xF0F0, 0x39C0, 0x7FE0, 0x2940, 0x0F00 },
	{ 0x0F00, 0x33C0, 0x43E0, 0x43E0, 0x83F0, 0x83F0, 0x83F0, 0x83F0, 0x43E0, 0x43E0, 0x33C0, 0x0F00 },
	{ 0xFFF0, 0x8010, 0x8010, 0x8010, 0x8010, 0x8010, 0x8010, 0xBFD0, 0xAD50, 0xBFD0, 0xFFF0, 0x0000 },
	{ 0xFFF0, 0x8010, 0x8010, 0x8010, 0x8010, 0x8010, 0x8010, 0xFFF0, 0x0600, 0x0600, 0x1F80, 0x0000 },
	{ 0x0F00, 0x36C0, 0x4920, 0x4920, 0xFFF0, 0x8910, 0x8910, 0xFFF0, 0x4920, 0x4920, 0x36C0, 0x0F00 },
};
static const u8 sw_tint[PG_N] = { C_SHAD, 20 + 36 * 3 + 6 * 1 + 4, C_DARK, 20 + 6 * 3 + 5, 20 + 6 * 2 + 5 };

/* ---- Display: the screen as the next start sets it ----
 *
 * What it is (its card, as the frame buffer's driver names it; its size),
 * its colors (256, or black and white: the black-and-white desktop, faster
 * on a NuBus card -- the 68k's only, a screen with 256 to be had), the
 * card's gamma correction (its driver's table: off, a straight one -- the
 * dark colors deeper). Kept in stage 2's settings block on the boot volume
 * (nugget.prefs=: where; the boot disk's third partition), each change at
 * once; taken by stage 2 at the next start (nugget.disp=: as it did this
 * time), Restart Now there when they differ.
 */
#define DP_W	400
#define DP_H	260
#define DP_LX	20
#define DP_VX	130
enum { DPB_COLOR, DPB_MONO, DPB_GAMMA, DPB_RESTART };

static const char *dp_card(void)
{
	if (!strncmp(fb_id, "Mac Disp", 8))
		return "Macintosh Display Card";
	if (!strcmp(fb_id, "DAFB") || !strcmp(fb_id, "Valkyrie") || !strncmp(fb_id, "OFfb", 4) ||
	    !strcmp(fb_id, "Civic") || !strcmp(fb_id, "RBV") || !strcmp(fb_id, "V8"))
		return "Built-in video";
	if (!strcmp(fb_id, "Generic NuBus"))
		return "A NuBus video card";
	return fb_id[0] ? fb_id : "-";
}

static void dp_radio(int x, int y, int on, const char *l, int en)
{
	int r, k;

	for (r = 0; r < 11; r++)
		for (k = 0; k < 11; k++) {
			if (nw_ring[r] & (0x8000 >> k))
				cpx(x + k, y + 1 + r, en ? C_BLACK : C_SHAD);
			if (on && (nw_dot[r] & (0x8000 >> k)))
				cpx(x + k, y + 1 + r, en ? C_BLACK : C_SHAD);
		}
	text_ink(x + 16, y, l, en ? C_BLACK : C_SHAD);
}

static void dp_check(int x, int y, int on, const char *l, int en)
{
	pix c = en ? C_BLACK : C_SHAD;
	int k;

	rect_c(x, y, 12, 12, c);
	if (on)
		for (k = 0; k < 8; k++) {
			cpx(x + 2 + k, y + 2 + k, c), cpx(x + 3 + k, y + 2 + k, c);
			cpx(x + 9 - k, y + 2 + k, c), cpx(x + 10 - k, y + 2 + k, c);
		}
	text_ink(x + 18, y - 1, l, c);
}

static void dp_draw(struct win *w, struct rect r)
{
	int x0 = w->x, y0 = w->y, mo = dp_mono_ok();
	char res[32], t[12];

	fill_c(r.x0, r.y0, r.x1, r.y1, C_WHITE);
	text(x0 + DP_LX, y0 + 16, "Display:", BLACK);
	text(x0 + DP_VX, y0 + 16, dp_card(), BLACK);
	text(x0 + DP_LX, y0 + 40, "Resolution:", BLACK);
	put_num(res, SW, 0);
	put_num(t, SH, 0);
	strcat(res, " x ");
	strcat(res, t);
	text(x0 + DP_VX, y0 + 40, res, BLACK);
	text_ink(x0 + DP_VX, y0 + 56, "As the monitor and its card set it.", C_SHAD);
	text(x0 + DP_LX, y0 + 88, "Colors:", BLACK);
	dp_radio(x0 + DP_VX, y0 + 88, !(DP.want & DP_MONO) || !mo, "256 Colors", DP.ok);
	dp_radio(x0 + DP_VX + 120, y0 + 88, (DP.want & DP_MONO) && mo, "Black & White", mo);
	text_ink(x0 + DP_VX, y0 + 106, CPU_PPC ? "The PowerPC card's desktop is always in color." :
		 !DP.color ? "This screen has black and white only." : "Black & White draws faster on a NuBus card.",
		 C_SHAD);
	text(x0 + DP_LX, y0 + 140, "Gamma:", BLACK);
	dp_check(x0 + DP_VX, y0 + 141, DP.want & DP_GAMMA, "Correct colors for the monitor", DP.ok);
	text_ink(x0 + DP_VX, y0 + 158, "Off: the darkest colors deeper.", C_SHAD);
	text(x0 + DP_LX, y0 + DP_H - 56, !DP.ok ? "These can't be kept: the startup disk wasn't found." :
	     DP.msg[0] ? DP.msg : dp_changed() ? "These take effect when you restart." : "", BLACK);
	rbutton(x0 + DP_W - 12 - DPB_W, y0 + DP_H - 30, DPB_W, SBTN_H, "Restart Now", 1,
		DP.held == DPB_RESTART && dp_changed(), dp_changed());
}


static int dp_at(int x, int y)
{
	if (y >= 86 && y < 104 && x >= DP_VX && x < DP_VX + 112)
		return DPB_COLOR;
	if (y >= 86 && y < 104 && x >= DP_VX + 120 && x < DP_VX + 250)
		return DPB_MONO;
	if (y >= 138 && y < 156 && x >= DP_VX && x < DP_VX + 240)
		return DPB_GAMMA;
	if (y >= DP_H - 30 && y < DP_H - 30 + SBTN_H && x >= DP_W - 12 - DPB_W && x < DP_W - 12)
		return DPB_RESTART;
	return -1;
}

static void dp_click(struct win *w, int x, int y, int dbl)
{
	int b = dp_at(x, y), was = DP.want;

	(void)dbl;
	if (!DP.ok || b < 0)
		return;
	if (b == DPB_RESTART) {
		if (dp_changed()) {
			DP.held = b;
			win_redraw(w);
		}
		return;
	}
	if (b == DPB_COLOR)
		DP.want &= ~DP_MONO;
	else if (b == DPB_MONO && dp_mono_ok())
		DP.want |= DP_MONO;
	else if (b == DPB_GAMMA)
		DP.want ^= DP_GAMMA;
	if (DP.want != was) {
		dp_save();
		win_redraw(w);
	}
}

static void dp_up(struct win *w, int x, int y)
{
	int b = DP.held;

	DP.held = -1;
	if (b < 0)
		return;
	win_redraw(w);
	if (x >= 0 && dp_at(x - w->x, y - w->y) == b)
		alert("Restart the " MACHINE " now, with the new display settings?", "Cancel", "Restart",
		      restart_ok);
}

static void dp_key(struct win *w, const char *k, int n)
{
	(void)w, (void)k, (void)n;
}

static void dp_close(struct win *w)
{
	(void)w;
	dp_win = NULL;
}

static const struct win_ops dp_ops = { dp_draw, dp_key, dp_close, dp_click, NULL, NULL, dp_up,
	.app = "Settings" };

static void dp_init(struct win *w)
{
	dp_win = w;
	DP.held = -1;
	DP.msg[0] = 0;
	dp_load();
}

/* ---- the window ---- */

static const struct win_ops *sw_ops_of(int p)
{
	return p == PG_GEN ? &st_ops : p == PG_APP || p == PG_DOCK ? &ap_ops : p == PG_DISP ? &dp_ops : &nw_ops;
}

static void sw_size(int p, int *w, int *h)
{
	*w = p == PG_GEN ? ST_W : p == PG_APP || p == PG_DOCK ? AP_W : p == PG_DISP ? DP_W : NW_W;
	*h = p == PG_GEN ? ST_H : p == PG_APP || p == PG_DOCK ? AP_H : p == PG_DISP ? DP_H : NW_H;
}

static int sw_height(void)
{
	int h = ST_H;

	if (AP_H > h) h = AP_H;
	if (NW_H > h) h = NW_H;
	if (DP_H > h) h = DP_H;
	return h;
}

/* (sw_pane where the page is now in the window: kept as it moves) */
static void sw_sync(void)
{
	void *d = sw_pane.data;
	int pw, ph;

	if (!sw_win || sw_page < 0)
		return;
	sw_size(sw_page, &pw, &ph);
	sw_pane = *sw_win;
	sw_pane.data = d;
	sw_pane.ops = sw_ops_of(sw_page);
	sw_pane.x = sw_win->x + SW_SB + (sw_win->w - SW_SB - pw) / 2;
	sw_pane.y = sw_win->y;
	sw_pane.w = pw;
	sw_pane.h = ph;
}

static void sw_leave(void)
{
	if (sw_page < 0)
		return;
	sw_sync();
	if (sw_pane.ops->close)
		sw_pane.ops->close(&sw_pane);
	sw_pane.data = NULL;
	if (sw_page == PG_APP || sw_page == PG_DOCK)
		ap_host = 0;
	sw_page = -1;
}

static void sw_enter(int p, int tab)
{
	sw_page = p;
	sw_pane.data = NULL;
	sw_sync();
	switch (p) {
	case PG_GEN:
		st_init(&sw_pane);
		break;
	case PG_APP:
	case PG_DOCK:
		ap_host = p == PG_APP ? 1 : 2;
		ap_tab = p == PG_DOCK ? AT_DOCK : tab < AT_DOCK ? tab : AT_WIN;
		ap_held = ap_drag = -1;
		ap_win = &sw_pane;
		break;
	case PG_DISP:
		dp_init(&sw_pane);
		break;
	default:
		NW.held = -1;
		nw_init(&sw_pane);
	}
}

static void sw_go(int p, int tab)
{
	if (p == sw_page) {
		if (p == PG_APP && tab < AT_DOCK && tab != ap_tab) {
			ap_tab = tab;
			win_redraw(sw_win);
		}
		return;
	}
	sw_leave();
	sw_enter(p, tab);
	win_redraw(sw_win);
}

/* (a page's own code done: the page it asked for, now) */
static void sw_after(void)
{
	if (!sw_calling && sw_next >= 0 && sw_win) {
		int p = sw_next;

		sw_next = -1;
		sw_go(p, sw_next_tab);
	}
}

#define SW_CALL(stmt)	do { sw_sync(); sw_calling++; stmt; sw_calling--; sw_after(); } while (0)

static void sw_draw_list(struct win *w)
{
	int i, x0 = w->x;

	fill_c(x0, w->y, x0 + SW_SB - 1, w->y + w->h, C_LITE);
	fill_c(x0 + SW_SB - 1, w->y, x0 + SW_SB, w->y + w->h, C_SHAD);
	for (i = 0; i < PG_N; i++) {
		int y = w->y + SW_IY + i * SW_IH, on = i == sw_page, r, k;

		if (on) {		/* (rounded: its corners the list's) */
			fill_c(x0 + 6, y + 1, x0 + SW_SB - 7, y + SW_IH - 1, 20 + 6 * 2 + 5);
			cpx(x0 + 6, y + 1, C_LITE), cpx(x0 + SW_SB - 8, y + 1, C_LITE);
			cpx(x0 + 6, y + SW_IH - 2, C_LITE), cpx(x0 + SW_SB - 8, y + SW_IH - 2, C_LITE);
		}
		/* its icon: a rounded square of its color, its glyph white */
		fill_c(x0 + 12, y + 4, x0 + 30, y + 22, sw_tint[i]);
		cpx(x0 + 12, y + 4, on ? 20 + 6 * 2 + 5 : C_LITE), cpx(x0 + 29, y + 4, on ? 20 + 6 * 2 + 5 : C_LITE);
		cpx(x0 + 12, y + 21, on ? 20 + 6 * 2 + 5 : C_LITE), cpx(x0 + 29, y + 21, on ? 20 + 6 * 2 + 5 : C_LITE);
		for (r = 0; r < 12; r++)
			for (k = 0; k < 12; k++)
				if (sw_glyph[i][r] & (0x8000 >> k))
					cpx(x0 + 15 + k, y + 7 + r, C_WHITE);
		text_ink(x0 + 38, y + (SW_IH - font_h) / 2, sw_names[i], on ? C_WHITE : C_BLACK);
	}
}

static void sw_draw(struct win *w, struct rect r)
{
	struct rect old = clip, sb, rest, pr;

	sw_sync();
	sb = r_and(r, R(w->x, w->y, w->x + SW_SB, w->y + w->h));
	if (!r_empty(sb)) {
		clip = sb;
		sw_draw_list(w);
	}
	rest = r_and(r, R(w->x + SW_SB, w->y, w->x + w->w, w->y + w->h));
	if (!r_empty(rest) && sw_page >= 0) {
		clip = rest;
		fill_c(rest.x0, rest.y0, rest.x1, rest.y1, sw_page == PG_APP || sw_page == PG_DOCK ? C_FACE : C_WHITE);
		pr = r_and(rest, w_content(&sw_pane));
		if (!r_empty(pr)) {
			clip = pr;
			sw_calling++;
			sw_pane.ops->draw(&sw_pane, pr);
			sw_calling--;
		}
	}
	clip = old;
}

static void sw_click(struct win *w, int x, int y, int dbl)
{
	int px, py;

	if (x < SW_SB) {
		int i = (y - SW_IY) / SW_IH;

		if (y >= SW_IY && i >= 0 && i < PG_N)
			sw_go(i, 0);
		return;
	}
	sw_sync();
	px = x - (sw_pane.x - w->x);
	py = y - (sw_pane.y - w->y);
	if (sw_page >= 0 && px >= 0 && py >= 0 && px < sw_pane.w && py < sw_pane.h && sw_pane.ops->click)
		SW_CALL(sw_pane.ops->click(&sw_pane, px, py, dbl));
}

static void sw_up(struct win *w, int x, int y)
{
	(void)w;
	if (sw_page >= 0 && sw_pane.ops->up)
		SW_CALL(sw_pane.ops->up(&sw_pane, x, y));
}

static void sw_key(struct win *w, const char *k, int n)
{
	if (n == 1 && (k[0] == 'W' - '@' || k[0] == 'Q' - '@')) {
		win_close(w);
		return;
	}
	if (sw_page >= 0 && sw_pane.ops->key)
		SW_CALL(sw_pane.ops->key(&sw_pane, k, n));
}

static void sw_tick(struct win *w)
{
	(void)w;
	if (sw_page >= 0 && sw_pane.ops->tick)
		SW_CALL(sw_pane.ops->tick(&sw_pane));
}

static void sw_close(struct win *w)
{
	(void)w;
	sw_leave();
	sw_win = NULL;
	sw_next = -1;
}

static const struct win_ops sw_ops = { sw_draw, sw_key, sw_close, sw_click, sw_tick, NULL, sw_up,
	.app = "Settings" };

/* Settings' page p (tab: Appearance's), its window opened if it isn't */
static int sw_route(int page, int tab)
{
	struct win *w;

	if (sw_calling) {
		sw_next = page;
		sw_next_tab = tab;
		return 1;
	}
	if (sw_win) {
		if (sw_win->tile)
			restore_tile(sw_win);
		else
			win_raise(sw_win);
		sw_go(page, tab);
		return 1;
	}
	w = new_win(SW_SB + SW_PW, sw_height(), "Settings", &sw_ops);
	if (!w)
		return 1;
	center_new(w);
	sw_win = w;
	sw_enter(page, tab);
	win_add(w);
	return 1;
}
#endif

/* ---- apps of their own: the SDK's (nugapp/, its wire nugapp/nugproto.h) ---- */

/*
 * A program built with the SDK runs as an app of the desktop's: started
 * here with two pipes (fds 3 and 4), it asks for windows and sends drawing
 * commands; each window keeps its picture here (1 bit a pixel, the
 * window's size), the commands drawn into it with the desktop's own
 * drawing (fb pointed at the picture), and what changed shown through
 * repaint. So a window uncovered is drawn at once, without the app, and
 * nothing here waits for it. The mouse and keys in its windows go to it.
 */
#ifdef PROFILE
#define NAPPC	5		/* (the Lisa: apps' memory, code too, moves and goes
				 * to the ProFile when short, so more fit) */
#else
#define NAPPC	3
#endif

struct appc {
	pid_t pid;
	pid_t was;			/* (gone: its pid, till it's reaped and told) */
	int reaped, st;			/* (reaped before its pipes said it went) */
	char name[24];			/* (for telling how it ended) */
	int opened;			/* it opened a window */
	int forced;			/* (Force Quit's: its end not told) */
	int in, out;			/* its messages; ours to it */
	int n;
	char run[64];			/* a ProFile app's copy: deleted after */
	int acks;			/* NP_DIRECT answers come (a lease taken back) */
#if !defined(MACPLUS) || defined(SE30)
	struct rect late;		/* (a lease taken back with no answer in time:
					 * drawn again once it comes -- what the app
					 * drew there till it read it, over ours) */
	struct rect late_rep;		/* (answered: to be drawn again, by the loop --
					 * from inside an app's batch it went after,
					 * over a lease given meanwhile, and took it
					 * back: again and again) */
#endif
	int place_id, place_x, place_y;	/* (NP_PLACE before its NP_OPEN: where
					 * that window opens, not centered) */
	int reading;			/* (in app_read: not to be read again inside) */
	char exe[64];			/* what it runs from */
#ifdef APPDISK
	char pfloc[80];			/* (from the ProFile: there, to try again) */
	char pfarg[170];
	int retried;
#endif
	u16 *buf;			/* NP_MAX bytes, while it runs (not in our
					 * bss: nugdesk's data, bss and stack are
					 * one block, kept under 32 KB) */
#ifdef APPMENUS
	u8 *menus;			/* its NP_MENUS (malloc'd), menus_len long */
	int menus_len, menus_gen;	/* (menus_gen: up each change) */
#endif
};

struct awin {
	struct appc *c;
	int id, pstride, down, lx, ly;
	pixb *pic;			/* NULL: drawn on the screen (NUG_REDRAWS) */
	struct rect dirty;		/* changed: to be shown */
	struct rect expose;		/* NUG_REDRAWS: to be drawn again by the app */
	int sized;			/* (just resized: it draws it all anyway) */
	int direct;			/* NPF_DIRECT: it would draw on the screen itself */
	int leased;			/* ...and may now, in lease (the content's rect) */
	struct rect lease;
	int moves, noptr;		/* NPF_MOVES, NPF_NOPTR */
	int mlx, mly;			/* (the last NE_MOVE's place) */
	long long mt;			/* (when: see aw_tick) */
	long long dt;			/* (the last NE_DRAG's time: the same) */
	short *hot;			/* (NP_HOT: x0 y0 x1 y1 shape, each; the
					 * window's terms) */
	int nhot;
#ifdef COLOR8
	pixb *dpic;			/* NUG_REDRAWS under the Dock: its rows from
					 * dsy down, drawn here, shown under the Dock */
	int dsy, dstride;
	struct rect ddirty;		/* (changed there: to be shown) */
#endif
};

/* an NE_MOVE held back (aw_tick): the loop's wait short till it's sent */
static int move_held;

static struct appc appcs[NAPPC];
#ifdef APPDISK
static struct appc *last_app;		/* (app_launch's latest) */

static int pfc_busy(const char *path)
{
	int i;

	for (i = 0; i < NAPPC; i++)
		if ((appcs[i].pid || appcs[i].was) && !strcmp(appcs[i].exe, path))
			return 1;
	return 0;
}

static void pfc_orphan(const char *path)
{
	int i;

	for (i = 0; i < NAPPC; i++)
		if ((appcs[i].pid || appcs[i].was) && !strcmp(appcs[i].exe, path))
			strcpy(appcs[i].run, path);
}

/* a ProFile app started from its copy: where from, to try again */
static int app_launch(const char *path, const char *run);
static int app_launch_pf(const char *path, const char *run)
{
	int r, retried = run_retry;

	last_app = NULL;
	r = app_launch(path, run);
	if (r >= 0 && last_app) {
		strcpy(last_app->pfloc, run_loc);
		strcpy(last_app->pfarg, run_arg);
		last_app->retried = retried;
		launch_wait_done();	/* (Wait, till its first window) */
		if (pending_wait)
			launch_wait = pending_wait;
		else {
			char m[60] = "Opening ";

			strncat(m, last_app->name, 40);
			strcat(m, "...");
			launch_wait = wait_open(m);
		}
		pending_wait = NULL;
		launch_app = last_app;
		launch_t = now_ms();
	}
	return r;
}

/* any app from the Apps menu or a folder: the same Wait box, "Opening
 * NAME...", till its first window opens (or it ends) -- Dillo, DOOM and
 * the rest take seconds before they show anything */
static void app_launch_wait(const char *path)
{
	char m[60] = "Opening ";

	last_app = NULL;
	if (app_launch(path, NULL) < 0 || !last_app)
		return;
	launch_wait_done();
	strncat(m, last_app->name, 40);
	strcat(m, "...");
	launch_wait = wait_open(m);
	launch_app = last_app;
	launch_t = now_ms();
}
#endif

static int is_app_file(const char *path)
{
	char t[8];
	int fd = open(path, O_RDONLY), ok_ = 0;

	if (fd < 0)
		return 0;
	if (lseek(fd, -8, SEEK_END) >= 0 && read(fd, t, 8) == 8)
		ok_ = !memcmp(t, NP_TRAILER, 8);
	close(fd);
	return ok_;
}

static void app_send(struct appc *c, int op, int id, const short *f, int nf, const void *d, int len)
{
	u8 m[4 + 2 * 8 + 256];
	int total = 4 + 2 * nf + len, i;

	if (!c || c->out < 0 || total > (int)sizeof(m))
		return;
	m[0] = total >> 8;
	m[1] = total;
	m[2] = op;
	m[3] = id;
	for (i = 0; i < nf; i++) {
		m[4 + 2 * i] = f[i] >> 8;
		m[5 + 2 * i] = f[i];
	}
	memcpy(m + 4 + 2 * nf, d, len);
	write(c->out, m, total);	/* (non-blocking: a full pipe drops it) */
}

#ifdef APPDISK
/* how a request the app made went (NE_DONE): 1 done */
static void app_done(struct appc *c, int okay)
{
	short f[1] = { okay };

	app_send(c, NE_DONE, 0, f, 1, NULL, 0);
}
#endif

static void aw_expose(struct awin *a, struct rect r)
{
	a->expose = r_empty(a->expose) ? r : R(min(a->expose.x0, r.x0), min(a->expose.y0, r.y0),
					       max(a->expose.x1, r.x1), max(a->expose.y1, r.y1));
}

/* its picture, onto the screen (r: within its content); with none
 * (NUG_REDRAWS), white, and the app asked to draw it again */
static void aw_draw(struct win *w, struct rect r)
{
	struct awin *a = w->data;
	int y, b0 = (r.x0 - w->x) >> 3, b1 = (r.x1 - 1 - w->x) >> 3, b;
	u8 m0 = 0xff >> ((r.x0 - w->x) & 7), m1 = 0xff << (7 - ((r.x1 - 1 - w->x) & 7));

	if (r_empty(r))
		return;
	if (!a->pic) {
#ifdef COLOR8
		if (a->dpic) {		/* (its rows under the Dock: kept) */
			struct rect s = r_and(r, R(w->x, w->y + a->dsy, w->x + w->w, w->y + w->h));

			for (y = s.y0; y < s.y1; y++)
				scr_cpy(fb[y * stride].p + s.x0,
				       a->dpic[(y - w->y - a->dsy) * a->dstride].p + (s.x0 - w->x), s.x1 - s.x0);
			if (!r_empty(s)) {
				if (r.y0 >= s.y0)
					return;
				r.y1 = s.y0;
			}
		}
#endif
		fill(r.x0, r.y0, r.x1, r.y1, WHITE);
		aw_expose(a, R(r.x0 - w->x, r.y0 - w->y, r.x1 - w->x, r.y1 - w->y));
		return;
	}
	if (b0 == b1)
		m0 &= m1;
	{
		/* (a row's middle copied whole, not a byte at a time: an app's
		 * window scrolled, the most of the desktop's time) */
		const pixb *s = a->pic + (r.y0 - w->y) * a->pstride;
		pixb *d = fb + r.y0 * STRIDE + (w->x >> 3);

		(void)b;
		for (y = r.y0; y < r.y1; y++, s += a->pstride, d += STRIDE) {
			b_cpy(&d[b0], &s[b0], m0);
			if (b0 != b1) {
				if (b1 - b0 > 1)
					memcpy(d + b0 + 1, s + b0 + 1, (b1 - b0 - 1) * sizeof(pixb));
				b_cpy(&d[b1], &s[b1], m1);
			}
		}
	}
}

#ifdef COLOR8
/*
 * A window drawn on the screen as its commands come (NUG_REDRAWS: GB Emu's)
 * with the Dock over its bottom: those rows drawn here instead, and shown
 * with the Dock over them (repaint, a band) -- drawn on the screen, the
 * game's frames went over the Dock, and it back over them: it flickered.
 * The window's first row there, or -1 (none: the Dock away from it).
 */
static struct rect dock_reach(void);

static int aw_strip(struct win *w)
{
	struct awin *a = w->data;
	struct rect d = DOCK_SHOWN && !w->tile ? r_and(w_content(w), dock_reach()) : R(0, 0, 0, 0);
	int sy = r_empty(d) ? -1 : d.y0 - w->y;

	if (a->dpic && (sy < 0 || sy != a->dsy || a->dstride != (w->w + 7) >> 3)) {
		free(a->dpic);
		a->dpic = NULL;
	}
	if (sy < 0 || a->dpic)
		return sy;
	a->dstride = (w->w + 7) >> 3;
	a->dsy = sy;
	if (!(a->dpic = malloc((long)a->dstride * (w->h - sy) * sizeof(pixb))))
		return -1;
	b_white(a->dpic, (long)a->dstride * (w->h - sy));
	a->ddirty = R(0, 0, 0, 0);
	aw_expose(a, R(0, sy, w->w, w->h));	/* (the app to draw it there) */
	return sy;
}
#endif

static int aw_pic(struct win *w)
{
	struct awin *a = w->data;

	free(a->pic);
	a->pstride = (w->w + 7) >> 3;
	a->pic = calloc(1, a->pstride * w->h * sizeof(pixb));	/* (white) */
#ifdef NATIVE
	if (a->pic)
		b_white(a->pic, (long)a->pstride * w->h);
#endif
	return a->pic ? 0 : -1;
}

static void aw_resized(struct win *w)
{
	struct awin *a = w->data;
	short f[2] = { w->w, w->h };

	if (a->pic)
		aw_pic(w);
	else
		a->sized = 1;		/* (NE_SIZE: it draws everything) */
	app_send(a->c, NE_SIZE, a->id, f, 2, NULL, 0);
}

static void lease_off(struct win *w);
#if !defined(MACPLUS) || defined(SE30)
static struct rect lease_or(struct rect a, struct rect b);
#endif

static void aw_close(struct win *w)
{
	struct awin *a = w->data;

	/* (its lease back first, the app's answer waited for: closed and the
	 * desktop drawn where it was, a game still drawing on the screen
	 * itself left its last frames there) */
	lease_off(w);
	app_send(a->c, NE_CLOSED, a->id, NULL, 0, NULL, 0);
	if (a->nhot && r_in(w_content(w), mx, my))
		ptr_shape(0);		/* (the arrow: picked again as it moves) */
	free(a->hot);
	free(a->pic);
#ifdef COLOR8
	free(a->dpic);
#endif
	free(a);
}

/* a line of the disk helper's answer, to the app that asked (NP_DISK) */
static void app_disk_k(const char *a, int i)
{
	app_send(&appcs[i], NE_DISK, 0, NULL, 0, a, min((int)strlen(a), 250));
}

/* the close box (or Option-W): closed, or (WF_ASKCLOSE) its app asked */
static void try_close(struct win *w)
{
#ifdef EDITOR
	if (w->ops == &ne_ops) {	/* (a document: "Save changes?" first) */
		ne_use(w);
		may_close(then_close);
		return;
	}
#endif
	if (w->flags & WF_ASKCLOSE) {
		struct awin *a = w->data;
		short f[1] = { 1 };

		app_send(a->c, NE_CLOSED, a->id, f, 1, NULL, 0);
		return;
	}
	win_close(w);
}

/* (an app's window's presses and drags logged, for finding why one's not
 * seen: /hd/nugui-trace there, to /hd/nugdesk-trace.log -- as nugui's) */
#ifdef SE30	/* (the Plus's desktop has no stdio: none there) */
static FILE *aw_trace(void)
{
	static int made;
	static FILE *f;

	if (!made) {
		made = 1;
		if (access("/hd/nugui-trace", F_OK) == 0 && (f = fopen("/hd/nugdesk-trace.log", "a")))
			setvbuf(f, NULL, _IOLBF, 0);
	}
	return f;
}
#define AWT(...)	do { if (aw_trace()) fprintf(aw_trace(), __VA_ARGS__); } while (0)
#else
#define AWT(...)	do { } while (0)
#endif

static void aw_click(struct win *w, int x, int y, int dbl)
{
	struct awin *a = w->data;
	short f[3] = { x, y, dbl ? 2 : 1 };

	AWT("%lld down %d,%d win %d\n", now_ms(), x, y, a->id);
	a->down = 1;
	a->lx = x;
	a->ly = y;
	app_send(a->c, NE_DOWN, a->id, f, 3, NULL, 0);
}

static void aw_up(struct win *w, int x, int y)
{
	struct awin *a = w->data;
	short f[2] = { mx - w->x, my - w->y };

	AWT("%lld up %d,%d down %d\n", now_ms(), f[0], f[1], a->down);
	if (!a->down)
		return;
	a->down = 0;
	app_send(a->c, NE_UP, a->id, f, 2, NULL, 0);
}

/*
 * Does an app's window need the loop's tick soon: an expose to send. (Not
 * otherwise: with any app open the desktop woke every 150 ms for nothing,
 * some 7% of the processor, typing's too. Its moves wake the loop anyway.)
 */
static int aw_due(struct win *w)
{
	struct awin *a = w->data;

	return !a->pic && !r_empty(a->expose);
}

static void aw_tick(struct win *w)
{
	struct awin *a = w->data;
	short f[2] = { mx - w->x, my - w->y };

	if (!a->pic && !r_empty(a->expose) && !quiet()) {
		short e[4] = { a->expose.x0, a->expose.y0, a->expose.x1, a->expose.y1 };

		if (!a->sized)
			app_send(a->c, NE_EXPOSE, a->id, e, 4, NULL, 0);
		a->expose = R(0, 0, 0, 0);
	}
	a->sized = 0;

	/* (the button up: its moves, to an app that follows them in front, or
	 * draws the pointer itself, leased) */
	if (!a->down && (f[0] != a->mlx || f[1] != a->mly) &&
	    ((a->moves && nwins && wins[nwins - 1] == w) || (a->leased && !a->noptr && !kc_draws()))) {
		/* (a game with no pointer over it -- Bricks' paddle -- draws a
		 * frame at most each 40 ms: its moves at most each 30, the last
		 * where it stopped. A hand's mouse is ~60 a second, each a wake
		 * of the game and a switch to it and back: the machine was all
		 * kernel, and the desktop's own pointer lagged) */
		long long t = 0;

		if (a->noptr && (t = blank_ms()) - a->mt < 30) {
			move_held = 1;
			return;
		}
		a->mt = t;
		a->mlx = f[0];
		a->mly = f[1];
		app_send(a->c, NE_MOVE, a->id, f, 2, NULL, 0);
	}
	if (!a->down || (f[0] == a->lx && f[1] == a->ly))
		return;
	/* (a drag's too at most each 30 ms, the last where it stopped: each
	 * one the game's wake and a switch there and back -- on the Plus a
	 * card dragged in Solitaire was mostly that, and jerky) */
	{
		long long t = blank_ms();	/* (by the blanks: the clock's 40 ms steps
						 * made it each 40 or 80 -- a fast drag a jump
						 * or two) */

		if (t - a->dt < 30) {
			AWT("%lld drag held %d,%d (t %lld dt %lld)\n", now_ms(), f[0], f[1], t, a->dt);
			move_held = 1;
			return;
		}
		a->dt = t;
	}
	a->lx = f[0];
	a->ly = f[1];
	AWT("%lld drag sent %d,%d\n", now_ms(), f[0], f[1]);
	app_send(a->c, NE_DRAG, a->id, f, 2, NULL, 0);
}

static void aw_key(struct win *w, const char *s, int n)
{
	struct awin *a = w->data;

	while (n > 0) {
		int k = n > 32 ? 32 : n;

		app_send(a->c, NE_KEY, a->id, NULL, 0, s, k);
		s += k;
		n -= k;
	}
}

static const struct win_ops aw_ops = { aw_draw, aw_key, aw_close, aw_click, aw_tick, aw_resized,
				       aw_up };

#if defined(COLOR8) && defined(MACPLUS)
/* (the screen a NuBus card's: slow to write -- vsh) */
static int dp_nubus(void)
{
#ifdef SETWIN
	/* (the kernel's own RAM screen, macfb.shadow: the card put by what
	 * changed already -- a copy here too only the same work again) */
	char b[4] = "";
	int fd = open("/sys/module/macfb/parameters/shadow", O_RDONLY);

	if (fd >= 0) {
		int n = read(fd, b, sizeof(b) - 1);

		close(fd);
		if (n > 0 && b[0] == '1')
			return 0;
	}
	return !strncmp(fb_id, "Mac Disp", 8) || !strcmp(fb_id, "Generic NuBus");
#else
	return 0;
#endif
}

/* (where apps draw their own windows: not known) */
static void vsh_leases(void)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->leased)
			vsh_inval(((struct awin *)wins[i]->data)->lease);
}
#endif

#ifdef APPMENUS
static int over_bar(void);
#endif

/* the pointer's shape where it is: over an app's window, its NP_HOT's; over
 * the bar between the sides' windows (or it dragged), left and right */
static void ptr_pick(void)
{
	int i, j, k = 0;

	for (i = nwins - 1; i >= 0 && open_menu < 0; i--) {
		struct win *w = wins[i];

		if (w->tile || !r_in(w_outer(w), mx, my))
			continue;
		if (w->ops == &aw_ops && r_in(w_content(w), mx, my)) {
			struct awin *a = w->data;
			int x = mx - w->x, y = my - w->y;

			for (j = 0; j < a->nhot; j++) {
				const short *h = a->hot + 5 * j;

				if (x >= h[0] && y >= h[1] && x < h[2] && y < h[3]) {
					k = h[4] >= 0 && h[4] < NPSHAPES ? h[4] : 0;
					break;
				}
			}
		}
		break;
	}
#ifdef APPMENUS
	if (open_menu < 0 && over_bar())
		k = 3;
#endif
	ptr_shape(k);
}

#ifdef APPMENUS
/* ---- the menu bar: the front app's menus (its NP_MENUS), as on the Mac ---- */

static struct appc *bar_app;		/* whose menus are in the bar (NULL: ours) */
static int bar_term;			/* (a terminal's: the Terminal's menus) */
static int bar_gen;
static char bar_tbuf[NBAR][16];

/* the app in front: its window on top, and the desktop not clicked since */
static struct appc *front_app(void)
{
	struct win *w = front();

	if (desk_focused() || !w || w->ops != &aw_ops)
		return NULL;
	return ((struct awin *)w->data)->c;
}

static const u8 *am_next(const u8 *p)
{
	return p + (p[0] == NPM_MENU ? 2 + p[1] : 5 + p[4]);
}

/* a terminal in front (the desktop not clicked since) */
static int front_term(void)
{
	struct win *w = front();

	return !desk_focused() && w && w->ops == &term_ops;
}

/* a built-in app's window in front (NugEdit, Settings...): its
 * name and menus the menu bar's, as an app's */
static const struct win_ops *bar_bops;

static struct win *front_builtin(void)
{
	struct win *w = front();

	return !desk_focused() && w && w->ops->app ? w : NULL;
}

static const struct win_ops *front_builtin_ops(void)
{
	struct win *w = front_builtin();

	return w ? w->ops : NULL;
}

/* the titles for what's in front, and where they go */
static void bar_set(void)
{
	struct appc *c = front_app();
	int i, k = 0, term = !c && front_term();
	struct win *bw = c || term ? NULL : front_builtin();

	nbar = 0;
	mtitles[nbar] = NULL;
	bar_k[nbar++] = 0;
	if (c || term || bw) {
		mtitles[nbar] = c ? c->name : term ? "NugTerm" : bw->ops->app;
		bar_k[nbar++] = BK_SWITCH;
	}
	if (bw) {
		for (i = 0; bw->ops->mnames && bw->ops->mnames[i] && nbar < NBAR - 1; i++) {
			mtitles[nbar] = bw->ops->mnames[i];
			bar_k[nbar++] = BK_WIN | i;
		}
	} else if (term) {
		mtitles[nbar] = "File";
		bar_k[nbar++] = BK_TERM | 0;
		mtitles[nbar] = "Edit";
		bar_k[nbar++] = BK_TERM | 1;
		mtitles[nbar] = "View";
		bar_k[nbar++] = BK_TERM | 2;
	} else if (c && c->menus) {
		const u8 *p = c->menus, *e = p + c->menus_len;

		for (; p < e && nbar < NBAR - 1; p = am_next(p))
			if (p[0] == NPM_MENU) {
				int l = min(p[1], (int)sizeof(bar_tbuf[0]) - 1);

				memcpy(bar_tbuf[nbar], p + 2, l);
				bar_tbuf[nbar][l] = 0;
				mtitles[nbar] = bar_tbuf[nbar];
				bar_k[nbar++] = BK_APP | k++;
			}
	} else
		for (i = 1; i < NMENUS; i++) {
			mtitles[nbar] = desk_titles[i];
			bar_k[nbar++] = i;
		}
	bar_app = c;
	bar_term = term;
	menu_pre_next = 0;		/* (its menus to draw ahead: menu_prerender) */
	bar_bops = bw ? bw->ops : NULL;
	bar_gen = c ? c->menus_gen : 0;
	layout_bar();
}

/* (each loop, no menu open: the bar again if what's in front has changed) */
static void bar_check(void)
{
	struct appc *c = front_app();
	struct rect old = clip;

	if (open_menu >= 0 || (c == bar_app && (!c || c->menus_gen == bar_gen) &&
				(c || front_term() == bar_term) &&
				(c || bar_term || front_builtin_ops() == bar_bops)))
		return;
	bar_set();
	ptr_hide_r(R(0, 0, SW, MBH));
	clip = R(0, 0, SW, MBH);
	draw_menubar();
	clip = old;
}

/* the front app's menu m, as items */
static void app_menu_build(int m)
{
	struct appc *c = bar_app;
	const u8 *p, *e;
	int k = -1, i = 0;

	if (!c || !c->menus)
		return;
	for (p = c->menus, e = p + c->menus_len; p < e; p = am_next(p)) {
		char l[32];
		int n;

		if (p[0] == NPM_MENU) {
			k++;
			i = 0;
			continue;
		}
		if (k == m) {
			n = min(p[4], (int)sizeof(l) - 1);
			memcpy(l, p + 5, n);
			l[n] = 0;
			add_mitem(l, n ? A_APPITEM : A_NONE, i, n && (p[3] & NPM_ON));
			if (menu_n) {
				mitems[menu_n - 1].key = p[2];
				mitems[menu_n - 1].check = (p[3] & NPM_CHECK) != 0;
			}
		}
		i++;
	}
}

/* c's top window (minimized or not), or NULL */
static struct win *app_top(struct appc *c, int tiles)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->c == c &&
		    (tiles || !wins[i]->tile))
			return wins[i];
	return NULL;
}

#ifdef COLOR8
/*
 * The Dock (OS-EX's, or always: Appearance's): along the screen's bottom,
 * over the windows, laid out as Mac OS X 10.2's -- the disk first (the
 * Finder's place), the apps (mail, the web, the work, the tools, games),
 * Settings last (System Preferences'), any others running after them; then
 * a line, the windows minimized (each a little picture of itself, its
 * app's icon at its corner: no tiles on the desktop while the Dock's up),
 * and the Trash (off the desktop then: dropped on here). A little triangle
 * under each running. The pointer over it: the icons near it larger (to
 * 52 pixels, less with distance), the one under it named above; crowded,
 * all of them smaller. A click: the app's window to the front (out of the
 * Dock, minimized), or the app started; a window minimized there back. Drawn
 * last, into what repaint draws (no flash); the windows under where it
 * reaches draw nothing to the screen themselves (w_clear, leases_check).
 */
#define DK_BASE		dk_size
#define DK_MIN		18	/* (crowded: each no smaller) */
#define DK_MAX		(dk_size + dk_magk * (96 - dk_size) / 10)
#define DK_GAP		6
#define DK_REACH	70	/* (how far the magnifying reaches) */
#define DK_N		40
#define DK_TOP		(DK_MAX + 6 + 22)	/* (its reach above the screen's bottom: the name too) */

/* (the apps', after Nugget HD, as they start: dragged on, off and along,
 * dk_list -- kept, dockapps=) */
static const char *const dk_favs[] = { "NugMail", "FrogSurf", "Dillo", "NugWrite", "NugFTP",
				       "NugTerm", "Calculator", "GB Emu", "DOOM", "ClassiCube", "Packages",
				       "Settings" };

static void dk_list_init(void)
{
	unsigned int i;

	if (dk_nlist >= 0)
		return;
	for (i = 0; i < sizeof(dk_favs) / sizeof(dk_favs[0]); i++)
		strcpy(dk_list[i], dk_favs[i]);
	dk_nlist = i;
}

/* a drag in the Dock: an item of its list held (dkd_from, its index; -1
 * an app not in it -- one running, or from a folder), where it'd go
 * (dk_ins: before that item of the list; -1 off it) */
static int dkp_x, dkp_y;		/* (pressed: where) */
static int dkd, dkd_from = -1, dkd_icon, dk_ins = -1;
static char dkd_name[32];
static struct rect dkd_was;		/* (where the icon was drawn, the pointer's) */
/* a launch: its icon bouncing till its window comes (or 5 s) -- dkb_name's */
static long long dkb_t0;
static int dkb_h, dkb_end = -1;		/* (how high now; the hop it ends on) */
#define DKB_MS	560			/* (a hop's) */
enum { DK_APP, DK_HD, DK_SET, DK_WIN, DK_TRASH, DK_HOLE };
struct dk_item {
	char name[32];
	int kind, icon, sdk, bi;	/* (sdk_names' or apps[]'s, else -1) */
	struct appc *c;			/* running: its app (an SDK one) */
	int term;			/* (built in: a window of it open -- NugTerm's, Settings') */
	struct win *mw;			/* (DK_WIN: the window) */
	int li;				/* (dk_list's index, else -1) */
	int x, s;			/* (laid out: its left, its size) */
};
static struct dk_item dk[DK_N];
static int ndk, dk_nfav, dk_x0, dk_w, dk_base = 32;

/* a minimized window's picture: what showed of it, made 32 across at most */
#define DK_TH	32
static struct dk_thumb {
	struct win *w;
	short tw, th;
	u8 px[DK_TH * DK_TH];
} dk_th[12];

static struct dk_thumb *thumb_of(struct win *w)
{
	unsigned int i;

	for (i = 0; i < sizeof(dk_th) / sizeof(dk_th[0]); i++)
		if (dk_th[i].w == w)
			return &dk_th[i];
	return NULL;
}

/* (w's picture taken from the screen, as it is now: each pixel of it the
 * average of up to 3 x 3 under it) */
static void thumb_take(struct win *w)
{
	struct rect o = r_and(w_outer(w), R(0, MBH, SW, SH));
	struct dk_thumb *t = thumb_of(w);
	int ow = o.x1 - o.x0, oh = o.y1 - o.y0, u, v;
	unsigned int i;

	for (i = 0; !t && i < sizeof(dk_th) / sizeof(dk_th[0]); i++) {	/* (one not in use) */
		int k;

		for (k = 0; k < nwins && !(wins[k] == dk_th[i].w && wins[k]->tile); k++)
			;
		if (k == nwins)
			t = &dk_th[i];
	}
	if (!t || ow < 2 || oh < 2) {
		if (t)
			t->w = NULL;
		return;
	}
	if (!pal8_made)
		pal8_make();
	t->w = w;
	t->tw = ow >= oh ? DK_TH : max(1, ow * DK_TH / oh);
	t->th = oh >= ow ? DK_TH : max(1, oh * DK_TH / ow);
	for (v = 0; v < t->th; v++)
		for (u = 0; u < t->tw; u++) {
			int x0 = o.x0 + u * ow / t->tw, x1 = o.x0 + (u + 1) * ow / t->tw;
			int y0 = o.y0 + v * oh / t->th, y1 = o.y0 + (v + 1) * oh / t->th;
			int sx = max(1, (x1 - x0 + 2) / 3), sy = max(1, (y1 - y0 + 2) / 3), n = 0, r = 0, g = 0, b = 0, x, y;

			for (y = y0; y < max(y1, y0 + 1); y += sy)
				for (x = x0; x < max(x1, x0 + 1); x += sx) {
#if defined(COLOR8) && defined(MACPLUS)
					const unsigned char *e = pal8_rgb[vsh_use() && (vsh_ok[y] >> (x >> 6) & 1) ?
						vsh[(size_t)y * STRIDE * sizeof(pixb) + x] : scr_fb[y * STRIDE].p[x]];
#else
					const unsigned char *e = pal8_rgb[scr_fb[y * STRIDE].p[x]];
#endif

					r += e[0], g += e[1], b += e[2], n++;
				}
			t->px[v * DK_TH + u] = pal8_near(r / n, g / n, b / n);
		}
}

static struct appc *dk_running(const char *name)
{
	char p[80];
	int i;

	strcpy(p, "/apps/");
	strncat(p, name, 40);
	for (i = 0; i < NAPPC; i++)
		if (appcs[i].pid && !strcmp(appcs[i].exe, p))
			return &appcs[i];
	return NULL;
}

/* (a terminal's window, the frontmost; NULL none) */
static struct win *dk_term(void)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (wins[i]->ops == &term_ops)
			return wins[i];
	return NULL;
}

/* (a window by its title, the frontmost; NULL none) */
static struct win *dk_titled(const char *t)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (!strcmp(wins[i]->title, t))
			return wins[i];
	return NULL;
}

static struct dk_item *dk_new(const char *name, int kind, int icon)
{
	struct dk_item *d = &dk[ndk];

	if (ndk >= DK_N)
		return NULL;
	memset(d, 0, sizeof(*d));
	strncpy(d->name, name, sizeof(d->name) - 1);
	d->kind = kind;
	d->sdk = d->bi = d->li = -1;
	d->icon = icon < 0 || icon >= ICON8_COUNT ? I_APP : icon;
	ndk++;
	return d;
}

static void dk_add(const char *name)
{
	struct dk_item *d;
	int i, bi = -1, sdk = -1;

#ifdef FINDER
	if (!strcmp(name, "Nugget HD")) {	/* (the Finder's place: always running) */
		if ((d = dk_new(dicons[0].name, DK_HD, I_HD)))
			d->term = 1;
		return;
	}
#endif
	if (!strcmp(name, "Settings")) {
#ifdef EDITOR
		if ((d = dk_new("Settings", DK_SET, app_icon("Settings"))))
			d->term = dk_titled("Settings") != NULL;
#endif
		return;
	}
	for (i = 0; i < NAPPS; i++)		/* (the desktop's own first: NugTerm's) */
		if (!strcmp(apps[i].name, name))
			bi = i;
	for (i = 0; i < nsdk && bi < 0; i++)
		if (!strcmp(sdk_names[i], name))
			sdk = i;
	if (sdk < 0 && bi < 0)
		return;
	if (!(d = dk_new(name, DK_APP, app_icon(name))))
		return;
	d->bi = bi;
	d->sdk = sdk;
	d->c = dk_running(name);
	d->term = bi >= 0 && !strcmp(name, "NugTerm") && dk_term();
}

/* (its items, and where each is with the pointer at mx_: -1 away) */
/* (the magnifying's eased curve summed, both sides of the pointer, 256ths:
 * a stretch k's extra width k times it / 65536) */
static long dk_ease_sum(void)
{
	static long e;
	int t;

	if (!e)
		for (t = 0; t < DK_REACH; t++) {
			int f_ = (DK_REACH - t) * 256 / DK_REACH;

			e += (t ? 2 : 1) * (f_ * f_ / 256 * (768 - 2 * f_) / 256);
		}
	return e;
}

static void dk_layout(int mx_)
{
	static long long scanned;
	int i, j, w0, x, sep;

	if (!scanned) {		/* (/apps: what's there -- after, dock_tick's, as it changes) */
		sdk_scan();
		scanned = 1;
	}
	ndk = 0;
	dk_list_init();
	dk_add("Nugget HD");
	for (i = 0; i <= dk_nlist; i++) {	/* (the list's, a hole where one's to go) */
		int n0 = ndk;

		if (dk_ins == i)
			dk_new("", DK_HOLE, I_APP);
		if (i == dk_nlist || (dkd && i == dkd_from))
			continue;
		dk_add(dk_list[i]);
		if (ndk > n0)
			dk[ndk - 1].li = i;
	}
	for (i = 0; i < NAPPC; i++) {	/* (the others running) */
		const char *b;

		if (!appcs[i].pid || strncmp(appcs[i].exe, "/apps/", 6))
			continue;
		b = appcs[i].exe + 6;
		if (dkd && !strcmp(b, dkd_name))
			continue;
		for (j = 0; j < ndk && strcmp(dk[j].name, b); j++)
			;
		if (j == ndk)
			dk_add(b);
	}
	dk_nfav = ndk;
	for (j = 1; j <= NSLOTS; j++)		/* (the windows minimized, in turn) */
		for (i = 0; i < nwins; i++)
			if (wins[i]->tile == j) {
				struct dk_item *d = dk_new(wins[i]->title, DK_WIN, wins[i]->icon);

				if (d)
					d->mw = wins[i];
			}
#ifdef FINDER
	dk_new("Trash", DK_TRASH, dicons[TRASH].icon);
#endif
	sep = ndk > dk_nfav && dk_nfav ? 9 : 0;
	for (dk_base = DK_BASE; dk_base > DK_MIN && ndk * dk_base + (ndk + 1) * DK_GAP + sep > SW - 24; dk_base--)
		;
	/* (crowded, its magnifying room on the screen too: each a little
	 * smaller, to three quarters -- what's still short, less magnified) */
	while (dk_magk && dk_base > max(DK_MIN, DK_BASE * 3 / 4) &&
	       ndk * dk_base + (ndk + 1) * DK_GAP + sep +
	       256L * (DK_MAX - dk_base) / (dk_base + DK_GAP) * dk_ease_sum() / 65536 > SW - 8)
		dk_base--;
	w0 = ndk * dk_base + (ndk + 1) * DK_GAP + sep;
	x = (SW - w0) / 2 + DK_GAP;
	for (i = 0; i < ndk; i++) {	/* (unmagnified, first) */
		dk[i].x = x;
		dk[i].s = dk_base;
		x += dk_base + DK_GAP + (i == dk_nfav - 1 ? sep : 0);
	}
	dk_x0 = (SW - w0) / 2;
	dk_w = w0;
	if (mx_ < 0 || !ndk)
		return;
	/*
	 * Magnified, as the Mac OS X Dock: the row stretched about the pointer,
	 * each pixel of it wider the nearer it is (eased: 3f^2 - 2f^3, within
	 * DK_REACH), its new place the stretched widths summed out from the
	 * pointer -- in 256ths, rounded once at the end. The icon under the
	 * pointer stays under it, and the rest move smoothly as it goes: not
	 * the whole row centered again on its width at each move (that width,
	 * rounded icon by icon, came out a pixel or two different each time --
	 * the row wobbled side to side).
	 */
	{
		static long P[2 * 2048 + 2];	/* (each pixel's place, 256ths, from a0) */
		int a0 = min(dk_x0, mx_), a1 = max(dk_x0 + w0, mx_), t;
		/* (the stretch at the pointer: an icon's cell, its icon and a gap,
		 * DK_MAX + DK_GAP wide there) */
		int k = 256 * (DK_MAX - dk_base) / (dk_base + DK_GAP);
		long acc;

		if (a1 - a0 > 2 * 2048)
			return;
		/* (the stretch at pixel t: 256 + k at the pointer, 256 DK_REACH off) */
		static short sc[DK_REACH];	/* (its stretch d pixels off: no divides a move) */
		static int sc_k = -1;

		static int sc_room = -1;
		long ease_sum = dk_ease_sum();

		/* (no wider, stretched, than the screen: else, a crowded Dock, it
		 * was moved in at its ends each move -- the whole row sliding) */
		if (k * ease_sum / 65536 > SW - 8 - w0)
			k = max(0, (int)((long)(SW - 8 - w0) * 65536 / ease_sum));
		if (sc_k != k || sc_room != SW - w0) {
			for (t = 0; t < DK_REACH; t++) {
				int f_ = (DK_REACH - t) * 256 / DK_REACH;

				sc[t] = 256 + k * (f_ * f_ / 256 * (768 - 2 * f_) / 256) / 256;
			}
			sc_k = k;
			sc_room = SW - w0;
		}
		/* (every pixel stretched alike, gaps too: what's beyond the reach
		 * moved by the same whatever the pointer's over -- the row's ends
		 * still, not breathing as it crossed icons and gaps. Each icon
		 * its stretched cell less a gap: magnified, they nearly touch) */
#define DK_SC(t)	({ int d_ = abs((t) - mx_); d_ < DK_REACH ? sc[d_] : 256; })
		P[mx_ - a0] = (long)mx_ * 256;
		for (t = mx_, acc = P[mx_ - a0]; t < a1; t++)
			P[t + 1 - a0] = acc += DK_SC(t);
		for (t = mx_, acc = P[mx_ - a0]; t > a0; t--)
			P[t - 1 - a0] = acc -= DK_SC(t - 1);
#undef DK_SC
#define DK_AT(t)	((int)((P[max(a0, min(a1, (t))) - a0] + 128) >> 8))
		for (i = 0; i < ndk; i++) {
			int u = dk[i].x, c0 = DK_AT(u - DK_GAP / 2), c1 = DK_AT(u + dk_base + DK_GAP / 2);

			dk[i].s = max(dk_base, min(DK_MAX, c1 - c0 - DK_GAP));
			dk[i].x = (c0 + c1 - dk[i].s) / 2;
		}
		x = DK_AT(dk_x0);
		dk_w = DK_AT(dk_x0 + w0) - x;
		dk_x0 = x;
#undef DK_AT
		/* (kept on the screen: at its ends, the row moved in) */
		t = dk_x0 < 0 ? -dk_x0 : dk_x0 + dk_w > SW ? SW - dk_x0 - dk_w : 0;
		if (t) {
			dk_x0 += t;
			for (i = 0; i < ndk; i++)
				dk[i].x += t;
		}
	}
}

/* (the Trash's place in it: the desktop's Trash, while the Dock's up) */
static struct rect dk_trash_rect(void)
{
	int i;

	for (i = 0; i < ndk; i++)
		if (dk[i].kind == DK_TRASH)
			return R(dk[i].x, SH - 5 - dk[i].s, dk[i].x + dk[i].s, SH - 3);
	return R(0, 0, 0, 0);
}

/* (the item that's w minimized, laid out as now: its square) */
static struct rect dk_win_rect(struct win *w)
{
	int i;

	for (i = 0; i < ndk; i++)
		if (dk[i].kind == DK_WIN && dk[i].mw == w)
			return R(dk[i].x, SH - 5 - dk[i].s, dk[i].x + dk[i].s, SH - 5);
	return R(SW / 2 - 16, SH - 37, SW / 2 + 16, SH - 5);
}

/* (Mac OS X's minimizing, as outlines: from a to b in a few steps) */
static void dk_zoom(struct rect a, struct rect b, int ms)
{
	int k;

	long long t0 = now_ms(), t;

	if (!dk_fx)		/* (the Dock's Settings: none) */
		return;
	/* (by the clock: 6 steps, ms each at most -- on the IIfx's card
	 * each outline's drawing took longer than the 14 ms waited between) */
	for (k = 1; k <= 6; k++) {
		int x0 = a.x0 + (b.x0 - a.x0) * k / 7, y0 = a.y0 + (b.y0 - a.y0) * k / 7;
		int x1 = a.x1 + (b.x1 - a.x1) * k / 7, y1 = a.y1 + (b.y1 - a.y1) * k / 7;

		outline_xor(x0, y0, x1 - x0, y1 - y0);
		if ((t = t0 + ms * k - now_ms()) > 0)
			usleep(t * 1000);
		outline_xor(x0, y0, x1 - x0, y1 - y0);
	}
}

/* (all it could reach: the windows under it don't draw there themselves) */
static struct rect dock_reach(void)
{
	int w = DK_N * (DK_BASE + DK_GAP) / 2 + 2 * (DK_MAX - DK_BASE) + 70;

	return R(max(0, SW / 2 - w), SH - DK_TOP, min(SW, SW / 2 + w), SH);
}

/* (what it covers now: its panel, its icons, the name) */
static struct rect dk_extent(void)
{
	int i, y0 = SH - DK_H;

	for (i = 0; i < ndk; i++)
		y0 = min(y0, SH - 5 - dk[i].s - (dkb_name[0] ? dk_size : 0));	/* (a bounce's too) */
	if (dk_mx >= 0)
		y0 = min(y0, SH - DK_TOP);
	return R(max(0, dk_x0 - 70), max(MBH, y0), min(SW, dk_x0 + dk_w + 70), SH);
}

/* an icon at x, y, s pixels square (its 32 scaled, nearest) */
static void icon8_at(int x, int y, int icon, int s)
{
	const u8 *p = icon8_px[icon];
	const unsigned int *m = icon8_mask[icon];
	int u, v, u0 = max(0, clip.x0 - x), u1 = min(s, min(clip.x1, surf_w) - x), step;
	static unsigned char sxs[256];	/* (each column's source: no divide a pixel --
					 * the Dock's icons, magnified, were most of its time) */
	static int sxs_s = -1;

	if (s <= 0 || s > 256 || u0 >= u1)
		return;
	if (sxs_s != s) {
		for (u = 0; u < s; u++)
			sxs[u] = u * 32 / s;
		sxs_s = s;
	}
	step = ((32 << 16) + s - 1) / s;	/* (rounded up: v * 32 / s exactly) */
	for (v = max(0, clip.y0 - y); v < s && y + v < clip.y1; v++) {
		int sy = (v * step) >> 16;
		unsigned int mr = m[sy];
		const u8 *pr = p + sy * 32;
		u8 *d = fb[(y + v) * stride].p + x;

		if (!mr)
			continue;
		for (u = u0; u < u1; u++) {
			int sx = sxs[u];

			if (mr & (0x80000000u >> sx))
				d[u] = pr[sx];
		}
	}
}

/* a minimized window's picture in its item's square (scaled, nearest), its
 * app's icon at its bottom right, half the size */
static void dk_thumb_at(const struct dk_thumb *t, const struct dk_item *d)
{
	int s = d->s, iw = max(1, t->tw * s / DK_TH), ih = max(1, t->th * s / DK_TH);
	int x = d->x + (s - iw) / 2, y = SH - 5 - s + (s - ih) / 2, u, v;

	int sx = (t->tw << 16) / iw, u0 = max(0, clip.x0 - x), u1 = min(iw, min(clip.x1, surf_w) - x);

	for (v = max(0, clip.y0 - y); v < ih && y + v < clip.y1; v++) {
		const u8 *p = t->px + (v * t->th / ih) * DK_TH;
		u8 *q = fb[(y + v) * stride].p + x;
		unsigned int a = (unsigned int)u0 * sx;	/* (16.16: no divide a pixel) */

		for (u = u0; u < u1; u++, a += sx)
			q[u] = p[a >> 16];
	}
	if (d->icon >= 0 && d->icon < ICON8_COUNT)
		icon8_at(d->x + s - s / 2, SH - 5 - s / 2, d->icon, s / 2);
}

static int dk_at(int x, int y)
{
	int i;

	if (y < SH - DK_MAX - 8)
		return -1;
	for (i = 0; i < ndk; i++) {	/* (between two: the halfway point theirs -- no gap
					 * where none is hot, the name blinking off) */
		int l = i ? (dk[i - 1].x + dk[i - 1].s + dk[i].x) / 2 : dk[i].x - DK_GAP / 2;
		int r = i < ndk - 1 ? (dk[i].x + dk[i].s + dk[i + 1].x) / 2 : dk[i].x + dk[i].s + DK_GAP / 2;

		if (x >= l && x < r && y >= SH - 7 - dk[i].s)
			return i;
	}
	return -1;
}

static void dock_draw(struct rect r)
{
	static u8 lt[256];
	static int lt_ok;
	struct rect old = clip, pan;
	int i, y0 = SH - DK_H, hot;

	if (!lt_ok) {			/* (the panel: what's behind, two thirds white) */
		for (i = 0; i < 256; i++) {
			int pr, pg, pb;

			pal8(i, &pr, &pg, &pb);
			lt[i] = pal8_near((pr + 2 * 255) / 3, (pg + 2 * 255) / 3, (pb + 2 * 255) / 3);
		}
		lt_ok = 1;
	}
	dk_layout(dk_mx);
	hot = dk_mx >= 0 ? dk_at(dk_mx, my) : -1;
	pan = R(dk_x0, y0, dk_x0 + dk_w, SH);
	clip = r_and(r, R(0, MBH, SW, SH));
	if (!r_empty(clip)) {
		int yy, xx;

		for (yy = max(clip.y0, pan.y0 + 1); yy < min(clip.y1, pan.y1); yy++) {
			int in = yy == pan.y0 + 1 ? 2 : yy == pan.y0 + 2 ? 1 : 0;	/* (round at the top) */
			u8 *d = fb[yy * stride].p;

			for (xx = max(clip.x0, pan.x0 + in); xx < min(min(clip.x1, pan.x1 - in), surf_w); xx++)
				d[xx] = xx == pan.x0 + in || xx == pan.x1 - in - 1 ? 7 : lt[d[xx]];
		}
		fill_c(pan.x0 + 3, pan.y0, pan.x1 - 3, pan.y0 + 1, 7);	/* (0xAA: its edge) */
		cpx(pan.x0 + 2, pan.y0 + 1, 7);
		cpx(pan.x1 - 3, pan.y0 + 1, 7);
		if (ndk > dk_nfav && dk_nfav) {	/* (the line before the others) */
			int lx = dk[dk_nfav].x - DK_GAP / 2 - 5;

			fill_c(lx, y0 + 6, lx + 1, SH - 4, 7);
			fill_c(lx + 1, y0 + 6, lx + 2, SH - 4, C_WHITE);
		}
		for (i = 0; i < ndk; i++) {
			struct dk_item *d = &dk[i];
			int cx = d->x + d->s / 2, up = dkb_h && !strcmp(d->name, dkb_name) ? dkb_h : 0;

			if (d->kind == DK_HOLE)		/* (where the one dragged would go) */
				continue;
			if (d->kind == DK_WIN && d->mw && d->mw->ops == &eyes_ops)	/* (still looking) */
				eyes_dock(d->mw, R(d->x, SH - 5 - d->s, d->x + d->s, SH - 5), 1);
			else if (d->kind == DK_WIN && thumb_of(d->mw))
				dk_thumb_at(thumb_of(d->mw), d);
			else
				icon8_at(d->x, SH - 5 - d->s - up, d->icon, d->s);
#ifdef FINDER
			if (d->kind == DK_TRASH && drag_hl() == TRASH) {	/* (dropped on: darker) */
				cope_init();
				ctint(d->x, SH - 5 - d->s, d->x + d->s, SH - 5, osx_shade[0]);
			}
#endif
			if (d->c || d->term) {	/* (running: a triangle under it) */
				cpx(cx, SH - 4, C_BLACK);
				fill_c(cx - 1, SH - 3, cx + 2, SH - 2, C_BLACK);
				fill_c(cx - 2, SH - 2, cx + 3, SH - 1, C_BLACK);
			}
		}
		if (hot >= 0) {		/* (its name, on a dark pill above it) */
			struct dk_item *d = &dk[hot];
			int tw = str_w(d->name), tx = d->x + d->s / 2 - tw / 2, ty = SH - 5 - d->s - font_h - 8;

			tx = max(dk_x0 - 60, min(tx, dk_x0 + dk_w + 60 - tw));
			fill_c(tx - 6, ty - 2, tx + tw + 6, ty + font_h + 2, 18);
			text_ink(tx, ty, d->name, C_WHITE);
		}
		if (dkd)		/* (the one dragged, at the pointer: over it all) */
			icon8_at(dkd_was.x0, dkd_was.y0, dkd_icon, dk_size);
	}
	clip = old;
}

/* once a second: /apps scanned again when it's changed, and the Dock drawn
 * again when what's in it, or running, has -- never from drawing it */
static int dk_force;

static void dock_tick(void)
{
	static long long at = -10000;
	static time_t mt;
	static unsigned int was;
	static struct rect ext;
	struct stat st;
	unsigned int sg = ndk;
	int i;

	if (!DOCK_SHOWN || (!dk_force && loop_ms - at < 1000 && loop_ms >= at))
		return;
	dk_force = 0;
	at = loop_ms;
	if (stat("/apps", &st) == 0 && st.st_mtime != mt) {
		mt = st.st_mtime;
		sdk_scan();
	}
	dk_layout(dk_mx);
	for (i = 0, sg = ndk; i < ndk; i++) {
		const char *n = dk[i].name;

		while (*n)
			sg = sg * 31 + (unsigned char)*n++;
		sg = sg * 7 + dk[i].icon * 2 + (dk[i].c || dk[i].term);
	}
	if (sg != was) {
		struct rect b = dk_extent();

		was = sg;
		repaint(r_empty(ext) ? b : R(min(ext.x0, b.x0), min(ext.y0, b.y0), max(ext.x1, b.x1), SH));
		ext = b;
	}
}

/* (what's in it changed: drawn again now) */
static void dock_refresh(void)
{
	dk_force = 1;
	dock_tick();
}

/* the pointer moved: the Dock magnified, or not, drawn again where it changed */
static struct rect dk_pill(int hot)
{
	struct dk_item *d;
	int tw, tx, ty;

	if (hot < 0 || hot >= ndk)
		return R(0, 0, 0, 0);
	d = &dk[hot];
	tw = str_w(d->name);
	tx = max(dk_x0 - 60, min(d->x + d->s / 2 - tw / 2, dk_x0 + dk_w + 60 - tw));
	ty = SH - 5 - d->s - font_h - 8;
	return R(tx - 6, ty - 2, tx + tw + 6, ty + font_h + 2);
}

static void r_grow(struct rect *u, struct rect r)
{
	if (r_empty(r))
		return;
	*u = r_empty(*u) ? r : R(min(u->x0, r.x0), min(u->y0, r.y0), max(u->x1, r.x1), max(u->y1, r.y1));
}

/* the pointer moved: the Dock magnified, or not, drawn again where it
 * changed -- the icons that moved or grew, the row's ends if they moved,
 * the name; not the whole Dock each move (its wallpaper, the windows
 * behind and every icon: the most of a move's time) */
static void dock_pointer(void)
{
	static short ox[DK_N], os[DK_N];
	struct rect a, b, u = R(0, 0, 0, 0);
	int nx, was_hot, hot, on, ox0, oe, i;

	if (!DOCK_SHOWN)
		return;
	dk_layout(dk_mx);
	a = dk_extent();
	was_hot = dk_mx >= 0 ? dk_at(dk_mx, my) : -1;
	nx = r_in(dk_mx >= 0 ? R(dk_x0 - 8, SH - DK_MAX - 8, dk_x0 + dk_w + 8, SH) :
			       R(dk_x0, SH - DK_H, dk_x0 + dk_w, SH), mx, my) ? mx : -1;
	if (nx == dk_mx && (nx < 0 || dk_at(nx, my) == was_hot))
		return;
	on = ndk;
	for (i = 0; i < ndk && i < DK_N; i++)
		ox[i] = dk[i].x, os[i] = dk[i].s;
	ox0 = dk_x0;
	oe = dk_x0 + dk_w;
	r_grow(&u, dk_pill(was_hot));
	dk_mx = nx;
	dk_layout(dk_mx);
	b = dk_extent();
	hot = dk_mx >= 0 ? dk_at(dk_mx, my) : -1;
	if (dkb_name[0] || dkd || on != ndk || ndk > DK_N) {
		repaint(R(min(a.x0, b.x0), min(a.y0, b.y0), max(a.x1, b.x1), SH));
		return;
	}
	for (i = 0; i < ndk; i++)
		if (ox[i] != dk[i].x || os[i] != dk[i].s) {	/* (the line before the others too) */
			r_grow(&u, R(ox[i] - DK_GAP - 6, SH - 6 - os[i], ox[i] + os[i] + 1, SH));
			r_grow(&u, R(dk[i].x - DK_GAP - 6, SH - 6 - dk[i].s, dk[i].x + dk[i].s + 1, SH));
		}
	if (ox0 != dk_x0)
		r_grow(&u, R(min(ox0, dk_x0) - 1, SH - DK_H - 1, max(ox0, dk_x0) + 4, SH));
	if (oe != dk_x0 + dk_w)
		r_grow(&u, R(min(oe, dk_x0 + dk_w) - 4, SH - DK_H - 1, max(oe, dk_x0 + dk_w) + 1, SH));
	r_grow(&u, dk_pill(hot));
	if (!r_empty(u))
		repaint(u);
}

/* a launch: its icon to bounce (Settings' choice) */
static void dk_bounce(const char *name)
{
	if (!dk_bounce_on)
		return;
	strncpy(dkb_name, name, sizeof(dkb_name) - 1);
	dkb_t0 = now_ms();
	dkb_h = 0;
	dkb_end = -1;
}

/* (the launched one's window up yet?) */
static int dkb_up(void)
{
	struct appc *c;

	if (!strcmp(dkb_name, "NugTerm"))
		return dk_term() != NULL;
	if (!strcmp(dkb_name, "Settings"))
		return dk_titled("Settings") != NULL;
	c = dk_running(dkb_name);
	return c && app_top(c, 0);
}

/* each loop: a bounce's next step; 1 while bouncing (the loop's wait short) */
static int dock_anim(void)
{
	long long t;
	int h, i, k;

	if (!dkb_name[0])
		return 0;
	if (!DOCK_SHOWN) {
		dkb_name[0] = 0;
		return 0;
	}
	t = now_ms() - dkb_t0;
	k = t / DKB_MS;
	if (dkb_end < 0 && (t > 5000 || (t > DKB_MS && dkb_up())))
		dkb_end = k;			/* (this hop its last) */
	if (dkb_end >= 0 && k > dkb_end)
		h = -1;
	else {
		int f = (int)(t % DKB_MS) * 256 / DKB_MS;

		h = dk_size * 3 / 4 * 4 * f * (256 - f) / 65536;
	}
	if (h == dkb_h)
		return 1;
	dk_layout(dk_mx);
	for (i = 0; i < ndk && strcmp(dk[i].name, dkb_name); i++)
		;
	dkb_h = h < 0 ? 0 : h;
	if (i < ndk)
		repaint(R(dk[i].x - 1, max(MBH, SH - 6 - dk[i].s - dk_size), dk[i].x + dk[i].s + 1, SH - 4));
	if (h < 0) {
		dkb_name[0] = 0;
		return 0;
	}
	return 1;
}

/* an item chosen (a click, let go on it) */
static void dk_activate(struct dk_item *d)
{
	struct win *w = NULL;

	switch (d->kind) {
	case DK_WIN:			/* minimized: back */
		if (d->mw && d->mw->tile)
			restore_tile(d->mw);
		return;
#ifdef FINDER
	case DK_TRASH:
		folder_open(TRASH, "", "Trash");
		return;
	case DK_HD:
		folder_open(0, dicons[0].path, dicons[0].name);
		return;
#endif
#ifdef EDITOR
	case DK_SET:
		if ((w = dk_titled("Settings"))) {
			if (w->tile)
				restore_tile(w);
			else
				win_raise(w);
		} else {
			dk_bounce(d->name);
			settings();
		}
		return;
#endif
	}
	if (d->c)			/* running: its window to the front */
		w = app_top(d->c, 1);
	else if (d->term)
		w = dk_term();
	if (w) {
		if (w->tile)
			restore_tile(w);
		else
			win_raise(w);
		return;
	}
	if (d->c)
		return;
	dk_bounce(d->name);		/* (started: bounced till its window's up) */
	if (d->sdk >= 0)
		sdk_run(d->sdk);
	else if (d->bi >= 0)
		apps[d->bi].run();
	return;
}

/* (dk_list: from's moved before to -- from -1, name put in; to -1, from's
 * taken off) */
static void dk_list_move(int from, int to, const char *name)
{
	char t[32];
	int i;

	dk_list_init();
	if (from >= 0) {
		strcpy(t, dk_list[from]);
		memmove(dk_list[from], dk_list[from + 1], (dk_nlist - from - 1) * sizeof(dk_list[0]));
		dk_nlist--;
		if (to > from)
			to--;
	} else {
		for (i = 0; i < dk_nlist; i++)
			if (!strcmp(dk_list[i], name))
				return;
		if (dk_nlist >= DK_LISTN)
			return;
		strncpy(t, name, sizeof(t) - 1);
		t[sizeof(t) - 1] = 0;
	}
	if (to < 0)
		return;
	if (to > dk_nlist)
		to = dk_nlist;
	memmove(dk_list[to + 1], dk_list[to], (dk_nlist - to) * sizeof(dk_list[0]));
	strcpy(dk_list[to], t);
	dk_nlist++;
}

/* where one dropped at x, y would go: before dk_list's item that; -1 not
 * near the Dock (its apps' part: Nugget HD first, the line after) */
static int dk_ins_at(int x, int y)
{
	int i;

	if (y < SH - DK_H - 24 || x < dk_x0 - 30 || x >= dk_x0 + dk_w + 30)
		return -1;
	for (i = 0; i < ndk; i++) {
		struct dk_item *d = &dk[i];

		if (d->kind == DK_WIN || d->kind == DK_TRASH || (d->kind == DK_APP && d->li < 0))
			break;
		if (d->kind == DK_HOLE && x < d->x + d->s)
			return dk_ins;
		if (d->li >= 0 && x < d->x + d->s / 2)
			return d->li;
	}
	return dk_nlist;
}

static struct rect r_join(struct rect a, struct rect b)
{
	if (r_empty(a))
		return b;
	if (r_empty(b))
		return a;
	return R(min(a.x0, b.x0), min(a.y0, b.y0), max(a.x1, b.x1), max(a.y1, b.y1));
}

/* (the hole moved to ins: the Dock drawn again where it changed) */
static void dk_hole(int ins)
{
	struct rect a;

	if (ins == dk_ins)
		return;
	a = dk_extent();
	dk_ins = ins;
	dk_layout(dk_mx);
	repaint(r_join(a, dk_extent()));
}

static char dkp_name[32];
static int dkp_kind;

static int dk_find(const char *name, int kind)
{
	int i;

	for (i = 0; i < ndk; i++)
		if (dk[i].kind == kind && !strcmp(dk[i].name, name))
			return i;
	return -1;
}

/* a press there: 1 taken (a click, or a drag, when it's let go or moves) */
static int dock_press(void)
{
	int i;

	if (!DOCK_SHOWN || dk_mx < 0)
		return 0;
	dk_layout(dk_mx);
	if ((i = dk_at(mx, my)) < 0)
		return r_in(R(dk_x0, SH - DK_H, dk_x0 + dk_w, SH), mx, my);	/* (its panel: nothing) */
	dkp = i;
	dkp_x = mx, dkp_y = my;
	strcpy(dkp_name, dk[i].name);
	dkp_kind = dk[i].kind;
	dkd = 0;
	return 1;
}

/* held and moved: an app's icon dragged (not Nugget HD's, the Trash's, a
 * window's) -- a hole in the Dock where it'd go, none off it */
static void dock_moved(void)
{
	struct rect was;
	int i;

	if (!dkd) {
		if (abs(mx - dkp_x) < 5 && abs(my - dkp_y) < 5)
			return;
		dk_layout(dk_mx);
		if ((i = dk_find(dkp_name, dkp_kind)) < 0 || (dkp_kind != DK_APP && dkp_kind != DK_SET))
			return;
		was = dk_extent();
		dkd = 1;
		dkd_from = dk[i].li;
		dkd_icon = dk[i].icon;
		strcpy(dkd_name, dk[i].name);
		dk_mx = -1;
		dk_ins = dkd_from;	/* (its own place, to start) */
		dkd_was = R(0, 0, 0, 0);
		dk_layout(dk_mx);
		repaint(r_join(was, dk_extent()));
	}
	was = dkd_was;
	dkd_was = R(mx - dk_size / 2, my - dk_size / 2, mx + dk_size - dk_size / 2, my + dk_size - dk_size / 2);
	repaint(r_join(was, dkd_was));
	dk_layout(dk_mx);
	dk_hole(dk_ins_at(mx, my));
}

/* let go: a click, or where the one dragged goes -- off the Dock, out of it */
static void dock_released(void)
{
	struct rect was = dk_extent();
	int i;

	dkp = -1;
	if (!dkd) {
		dk_layout(dk_mx);
		if ((i = dk_find(dkp_name, dkp_kind)) >= 0 && dk_at(mx, my) == i)
			dk_activate(&dk[i]);
		return;
	}
	was = r_join(was, dkd_was);
	if (dk_ins >= 0 || dkd_from >= 0)
		dk_list_move(dkd_from, dk_ins, dkd_name);
	dkd = 0;
	dkd_from = dk_ins = -1;
	dk_layout(dk_mx);
	repaint(r_join(was, dk_extent()));
	prefs_save();
}

#ifdef FINDER
/* (an app's file being dragged from a folder: its name, if the Dock can
 * have it) */
static const char *dock_drag_app(void)
{
	struct folder *f = drag_folder();
	struct dk_item *d;
	int n0 = ndk;
	const char *name;

	if (!f || drag.item < 0 || drag.item >= f->n || f->items[drag.item].kind != K_APP)
		return NULL;
	name = f->items[drag.item].name;
	dk_add(name);			/* (one it knows: it'd be added) */
	if (ndk == n0)
		return NULL;
	d = &dk[--ndk];
	(void)d;
	return name;
}

/* a file dragged: over the Dock, an app's -- the hole where it'd go */
static void dock_file_moved(void)
{
	const char *n;

	if (!DOCK_SHOWN)
		return;
	dk_layout(dk_mx);
	n = dock_drag_app();
	dk_hole(n && r_empty(r_and(dk_trash_rect(), R(mx, my, mx + 1, my + 1))) ? dk_ins_at(mx, my) : -1);
}

/* let go there: the app put in the Dock; 1 taken */
static int dock_file_drop(void)
{
	const char *n;
	int at = dk_ins;

	if (!DOCK_SHOWN || at < 0)
		return 0;
	n = dock_drag_app();
	dk_hole(-1);
	if (!n)
		return 0;
	dk_list_move(-1, at, n);
	dk_layout(dk_mx);
	repaint(dk_extent());
	prefs_save();
	return 1;
}
#else
static void dock_file_moved(void) { }
static int dock_file_drop(void) { return 0; }
#endif
#endif

/* an item of c's chosen: Close and Quit ours (as close boxes), the rest its */
static void app_choose(struct appc *c, int id)
{
	struct win *w = app_top(c, 0);

	if (id == NPM_CLOSE) {
		if (w)
			try_close(w);
		return;
	}
	if (id == NPM_QUIT) {
		struct win *ws[NAPPC * NP_MAXWIN];
		int i, n = 0;

		for (i = 0; i < nwins && n < (int)(sizeof(ws) / sizeof(ws[0])); i++)
			if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->c == c)
				ws[n++] = wins[i];
		if (!n && c->pid)
			kill(c->pid, SIGTERM);
		while (n-- > 0) {		/* (each still there: a close may close others) */
			for (i = 0; i < nwins && wins[i] != ws[n]; i++)
				;
			if (i < nwins)
				try_close(ws[n]);
		}
		return;
	}
	{
		short f[1] = { id };

		app_send(c, NE_MENU, w ? ((struct awin *)w->data)->id : 0, f, 1, NULL, 0);
	}
}

/* item i of the bar's title t (an app's menu) chosen */
static void app_item(int t, int i)
{
	struct appc *c = bar_app;
	const u8 *p, *e;
	int k = -1, j = 0, m = bar_k[t] & 0x3f;

	if (!c || !c->menus)
		return;
	for (p = c->menus, e = p + c->menus_len; p < e; p = am_next(p)) {
		if (p[0] == NPM_MENU) {
			k++;
			j = 0;
			continue;
		}
		if (k == m && j == i) {
			if (p[3] & NPM_ON)
				app_choose(c, p[0] << 8 | p[1]);
			return;
		}
		j++;
	}
}

/* title t a moment black, as a Command-key chooses from its menu */
static void title_flash(int t)
{
	struct rect old = clip;

	clip = R(0, 0, SW, MBH);
	ptr_hide_r(R(0, 0, SW, MBH));
	if (t < nbar) {
		draw_title(t, 1);
		usleep(60000);
		draw_title(t, 0);
	}
	clip = old;
}

static void app_minimize(struct appc *c);

/* Command-Q, -M: the application menu's Quit, Minimize */
static void app_flash_name(struct appc *c, int key)
{
	if (c != bar_app)
		bar_set();
	title_flash(1);
	if (key == 'Q')
		app_choose(c, NPM_QUIT);
	else
		app_minimize(c);
}

/* a Command-key (Ctrl: the letter's control code) of the front app's items:
 * chosen, its menu's title flashed; 0 if none of its items has it on */
static int app_key(int ch)
{
	struct appc *c = front_app();
	const u8 *p, *e;
	int key, t = 1;

	if (!c || ch < 1 || ch > 26 || ch == 8 || ch == 9 || ch == 10 || ch == 13)
		return 0;
	key = 'A' + ch - 1;
	for (p = c->menus, e = p + c->menus_len; p && p < e; p = am_next(p)) {
		if (p[0] == NPM_MENU) {
			t++;
			continue;
		}
		if (p[2] == key && (p[3] & NPM_ON)) {
			if (c != bar_app)
				bar_set();
			title_flash(t);
			app_choose(c, p[0] << 8 | p[1]);
			return 1;
		}
	}
	if (key == 'Q' || key == 'M') {	/* Quit, Minimize: the application menu's */
		app_flash_name(c, key);
		return 1;
	}
	return 0;
}

static struct win *app_menu_win(void);

/* the application menu: About, Maximize, Minimize, Quit -- the app's in front, or
 * the terminals' (no Command-keys there: Command is the shell's Control) */
static void switch_menu(void)
{
	const char *name = bar_app ? bar_app->name : bar_bops ? bar_bops->app : "NugTerm";
	char l[40];

	strcpy(l, "About ");
	strncat(l, name, sizeof(l) - 10);
	strcat(l, "...");
	add_mitem(l, A_APPSW, 0xfd, 1);
	add_mitem("", A_NONE, 0, 0);		/* (a line under About) */
	{
		struct win *w = app_menu_win();

		add_mitem(w && w->zoomed ? "Restore Size" : "Maximize", A_APPSW, 0xfb,
			  w && (w->flags & (WF_GROW | WF_OWNGROW)));
	}
	add_mitem("Minimize", A_APPSW, 0xfc, 1);
	if (bar_app)
		mitems[menu_n - 1].key = 'M';
	add_mitem("", A_NONE, 0, 0);
	strcpy(l, "Quit ");
	strncat(l, name, sizeof(l) - 6);
	add_mitem(l, A_APPSW, 0xfe, 1);
	if (bar_app)
		mitems[menu_n - 1].key = 'Q';
}

/* the window the application menu's Minimize and Maximize are for */
static struct win *app_menu_win(void)
{
	struct win *w;

	if (bar_bops)
		return front_builtin();
	if (bar_app)
		return app_top(bar_app, 0);
	return (w = front()) && w->ops == &term_ops ? w : NULL;
}

/*
 * A window that can be resized: as big as the screen below the menu bar
 * (its sides' frame just off the screen, as the Mac's zoom), or,
 * maximized already, back where and as it was.
 */
static void maximize(struct win *w)
{
	struct rect was;

	if (!w || w->tile || !(w->flags & (WF_GROW | WF_OWNGROW)))
		return;
	was = w_outer(w);
	w->side = 0;
	if (w->zoomed) {
		w->x = w->zx, w->y = w->zy, w->w = w->zw, w->h = w->zh;
		w->zoomed = 0;
	} else {
		w->zx = w->x, w->zy = w->y, w->zw = w->w, w->zh = w->h;
		w->x = 0;
		w->y = MBH + TOP;
		w->w = SW;
		w->h = SH - w->y - grow_h(w) - 1 - (DOCK_SHOWN ? DK_H : 0);
		w->zoomed = 1;
	}
	if (w->ops->resized)
		w->ops->resized(w);
	repaint(w_outer(w));
	repaint_minus(was, w_outer(w));
}

/*
 * A window that can be resized, let go of with the pointer at the screen's
 * left or right edge (side 1, 2): that half of the screen below the menu
 * bar, the two halves' frames one line in the middle, the outer side's
 * just off the screen (as maximized). As maximized: Restore Size puts it
 * back where and as it was.
 */
/*
 * The two halves: split_x the right one's content's left (on a byte), the
 * left one's right frame 3 before it; between the two frames the bar, a
 * gray pixel wide, drawn as the desktop's (in the gap: no window's) -- when
 * there's a window at each side, it's dragged (the bar or either frame
 * beside it) to move the split, each side's windows made wider or narrower
 * with it.
 */
static int split_x, bar_shown = -1;	/* (split_x SW / 2 at the start: main; bar_shown: its x drawn, -1 none) */
static int bar_drag, bar_dx, bar_nx;		/* (dragged: its outline at bar_nx) */

#define BAR_GAP		3			/* (the left frame to the right content) */

/* (a window at that side, showing -- not w; NULL none) */
static struct win *side_win(int side, struct win *not)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (wins[i]->side == side && !wins[i]->tile && wins[i] != not)
			return wins[i];
	return NULL;
}

static struct rect bar_rect(int x)
{
	return R(x - BAR_GAP + 1, MBH, x - 1, SH);
}

/* (the pointer on the bar or a frame beside it -- no other window in front
 * of it there -- or dragging it) */
static int over_bar(void)
{
	int i;

	if (bar_drag)
		return 1;
	if (bar_shown < 0 || !r_in(R(bar_shown - BAR_GAP, MBH, bar_shown, SH), mx, my))
		return 0;
	for (i = nwins - 1; i >= 0; i--)
		if (!wins[i]->tile && r_in(w_outer(wins[i]), mx, my))
			return wins[i]->side != 0;
	return 1;
}

static void bar_draw(void)
{
	struct rect b, old = clip;
	int y, cy;

	if (bar_shown < 0)
		return;
	b = bar_rect(bar_shown);
	clip = r_and(clip, b);
	if (!r_empty(clip)) {
		fill(b.x0, b.y0, b.x1, b.y1, GRAY);
		cy = (b.y0 + b.y1) / 2;		/* (at its middle a darker gray: a grip) */
		for (y = cy - 9; y < cy + 9; y += 2)
			fill(b.x0, y, b.x1, y + 1, BLACK);
	}
	clip = old;
}

/* (the bar drawn, or taken away, as the windows are now) */
static void split_check(void)
{
	int now = side_win(1, NULL) && side_win(2, NULL) ? split_x : -1, was = bar_shown;

	if (now == was || dragging || sizing || bar_drag)
		return;
	bar_shown = now;
	if (was >= 0)
		repaint(bar_rect(was));
	if (now >= 0)
		repaint(bar_rect(now));
}

/* (w at its side, as split_x has it) */
static void side_place(struct win *w)
{
	w->x = w->side == 1 ? 0 : split_x;
	w->y = MBH + TOP;
	w->w = w->side == 1 ? split_x - BAR_GAP : SW - split_x;
	w->h = SH - w->y - grow_h(w) - 1 - (DOCK_SHOWN ? DK_H : 0);
	w->w = max(w->w, w->minw);
	w->h = max(w->h, w->minh);
}

static void tile_half(struct win *w, int side)
{
	struct rect was = w_outer(w);

	if (!w->zoomed)
		w->zx = w->x, w->zy = w->y, w->zw = w->w, w->zh = w->h;
	if (!side_win(1, w) && !side_win(2, w))	/* (none else at a side: halves again) */
		split_x = SW / 2;
	w->side = side;
	side_place(w);
	w->zoomed = 1;
	if (w->ops->resized)
		w->ops->resized(w);
	repaint(w_outer(w));
	repaint_minus(was, w_outer(w));
	split_check();
}

/* the bar let go at x: each side's windows (the minimized too, for when
 * they're back) to it */
static void split_to(int x)
{
	int i;

	if (x == split_x)
		return;
	split_x = x;
	for (i = 0; i < nwins; i++)
		if (wins[i]->side) {
			side_place(wins[i]);
			if (wins[i]->ops->resized)
				wins[i]->ops->resized(wins[i]);
		}
	bar_shown = split_x;
	repaint(R(0, MBH, SW, SH));	/* (both halves and the bar: drawn aside, put at once) */
}

/* (the bar's x for the pointer at mx: on a byte, each side's windows no
 * narrower than they may be) */
static int bar_at(int x)
{
	int lo = 64, hi = SW - 64, i;

	x = (x + 4) & ~7;
	for (i = 0; i < nwins; i++)
		if (wins[i]->side == 1)
			lo = max(lo, wins[i]->minw + BAR_GAP);
		else if (wins[i]->side == 2)
			hi = min(hi, SW - wins[i]->minw);
	return x < lo ? (lo + 7) & ~7 : x > hi ? hi & ~7 : x;
}

/* c's window in front, minimized */
static void app_minimize(struct appc *c)
{
	struct win *w = app_top(c, 0);

	if (w)
		minimize(w);
}

static void term_about(void)
{
	/* (an alert: four lines, 47 characters each, at most) */
	alert("NugTerm\n"
	      SYSNM " Linux's own, built into the desktop:\n"
	      "a shell (BusyBox's) in a window. Command-C\n"
	      "stops a command (Command is the Control key).",
	      "OK", NULL, NULL);
}

/* every terminal closed */
static void term_quit_all(void)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (i < nwins && wins[i]->ops == &term_ops)
			try_close(wins[i]);
}

static void app_switch(int i)
{
	struct win *w;

	if (bar_bops) {			/* a built-in app's */
		struct win *f = front_builtin();
		char m[80];
		int k;

		if (i == 0xfd) {
			m[0] = 0;
			cat(m, sizeof(m), bar_bops->app, "\nNugget Linux's own, built into the desktop.",
			    (char *)0);
			alert(m, "OK", NULL, NULL);
		} else if (i == 0xfc && f)
			minimize(f);
		else if (i == 0xfb)
			maximize(f);
		else if (i == 0xfe)	/* (each of its windows: an editor asks first) */
			for (k = nwins - 1; k >= 0; k--)
				if (k < nwins && wins[k]->ops == bar_bops)
					try_close(wins[k]);
		return;
	}
	if (i == 0xfd) {		/* About: the app's own box (the SDK's) */
		if (bar_app) {
			short f[1] = { NPM_ABOUT };

			w = app_top(bar_app, 0);
			app_send(bar_app, NE_MENU, w ? ((struct awin *)w->data)->id : 0, f, 1,
				 bar_app->name, strlen(bar_app->name));
		} else
			term_about();
	} else if (i == 0xfb) {		/* Maximize, or back */
		maximize(app_menu_win());
	} else if (i == 0xfc) {		/* Minimize */
		if (bar_app)
			app_minimize(bar_app);
		else if ((w = front()) && w->ops == &term_ops)
			minimize(w);
	} else if (i == 0xfe) {		/* Quit */
		if (bar_app)
			app_choose(bar_app, NPM_QUIT);
		else
			term_quit_all();
	}
}

/* NugTerm's menus: File, Edit, View (its sizes, clearing, its settings) */
enum { TI_NEW = 1, TI_CLOSE, TI_COPYSCR, TI_PASTE, TI_SAVE, TI_COPY, TI_ALL, TI_SIZE1, TI_SIZE2,
       TI_SIZE3, TI_CLEAR, TI_CLEARSB, TI_RESET, TI_BELL, TI_UNDER, TI_JUMP, TI_DARK, TI_BOLD, TI_GLASS, TI_PREFS };

/* the most rows and columns that fit on the screen */

static void term_menu_build(int m)
{
	struct win *w = front();
	struct term *t = w && w->ops == &term_ops ? w->data : NULL;
	char l[16], *p;

	if (m == 0) {
		add_mitem("New NugTerm", A_TERMITEM, TI_NEW, 1);
#ifdef EDITOR
		add_mitem("Save Text As...", A_TERMITEM, TI_SAVE, t != NULL);
#endif
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Close", A_TERMITEM, TI_CLOSE, 1);
	} else if (m == 1) {
		add_mitem("Copy", A_TERMITEM, TI_COPY, t && t->sel_on);
		add_mitem("Copy Screen", A_TERMITEM, TI_COPYSCR, t != NULL);
		add_mitem("Paste", A_TERMITEM, TI_PASTE, !access("/tmp/.clipboard", F_OK));
		add_mitem("Select All", A_TERMITEM, TI_ALL, t != NULL);
	} else {
		p = put_num(put_str(l, "80 x "), min(24, nt_max_rows()), 0);
		*p = 0;
		add_mitem(l, A_TERMITEM, TI_SIZE1, t != NULL);
		add_mitem("80 x 20", A_TERMITEM, TI_SIZE2, t != NULL);
		add_mitem("Largest", A_TERMITEM, TI_SIZE3, t != NULL);
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Clear Screen", A_TERMITEM, TI_CLEAR, t != NULL);
		add_mitem("Clear Scrollback", A_TERMITEM, TI_CLEARSB, t && t->nsb);
		add_mitem("Reset", A_TERMITEM, TI_RESET, t != NULL);
		add_mitem("", A_NONE, 0, 0);
#ifdef MACPLUS
		add_mitem("Beep on Bell", A_TERMITEM, TI_BELL, 1);
		mitems[menu_n - 1].check = nt_bell;
#endif
		add_mitem("Underline Cursor", A_TERMITEM, TI_UNDER, 1);
		mitems[menu_n - 1].check = nt_under;
		add_mitem("Scroll to Bottom on Typing", A_TERMITEM, TI_JUMP, 1);
		mitems[menu_n - 1].check = nt_jump;
		add_mitem("", A_NONE, 0, 0);
		add_mitem("White on Black", A_TERMITEM, TI_DARK, 1);
		mitems[menu_n - 1].check = nt_dark;
		add_mitem("Bold for Bold and Color", A_TERMITEM, TI_BOLD, 1);
		mitems[menu_n - 1].check = nt_bold;
		add_mitem("Translucent Background", A_TERMITEM, TI_GLASS, 1);
		mitems[menu_n - 1].check = nt_glass;
#ifdef COLOR8
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Settings...", A_TERMITEM, TI_PREFS, 1);	/* (all of them, and how see-through) */
#endif
	}
}

/* a built-in app's menu m (NugEdit's File, Edit): its window's own, built
 * as its strip would, chosen through it */
static int bar_win_m;

static void win_menu_build(int m)
{
	struct win *w = front_builtin();
	int x, y, i;

	if (!w || !w->ops->menus)
		return;
	w->ops->menus->build(w, m, &x, &y);
	for (i = 0; i < menu_n; i++)
		if (mitems[i].label[0])
			mitems[i].action = A_WINITEM;
	bar_win_m = m;
}

static void win_item(int i)
{
	struct win *w = front_builtin();

	if (w && w->ops->menus)
		w->ops->menus->choose(w, bar_win_m, i);
}

/* the text from line L0 to (not with) position e, its lines' trailing
 * blanks off, into fd (the selection's: from position a) */
static void term_text(struct term *t, int fd, unsigned long a, unsigned long e)
{
	char buf[TCOLS + 1];
	unsigned long L;

	for (L = a / 128; L <= e / 128; L++) {
		int c0 = L == a / 128 ? (int)(a % 128) : 0, c1, n = t_line(t, L, buf);

		if (n < 0)
			continue;
		t_plain(buf, n);
		c1 = L == e / 128 ? min(n, (int)(e % 128)) : n;
		if (L > a / 128)
			write(fd, "\n", 1);
		if (c1 > c0)
			write(fd, buf + c0, c1 - c0);
	}
}

/* the first and last positions of everything kept (the screen's blank
 * rows at the bottom left out) */
static void term_all(struct term *t, unsigned long *a, unsigned long *e)
{
	char buf[TCOLS];
	int r = t->rows - 1, n = 0;

	while (r > 0 && (n = t_line(t, t->sb_total + r, buf)) <= 0)
		r--;
	if (r == 0)
		n = max(0, t_line(t, t->sb_total, buf));
	*a = (t->sb_total - t->nsb) * 128;
	*e = (t->sb_total + r) * 128 + n;
}

#ifdef EDITOR
/* Save Text As: the whole of it, onto the RAM disk or a Mac disk */
static void nt_saved(const char *a, int d)
{
	char wy[100], m[160];

	unlink("/tmp/.ntsave");
	if (ok(a)) {
		char n[2] = { '0' + d, 0 };

		hfs_ask(NULL, 0, "f", n, NULL);		/* (written out) */
		refresh_vol(2 + d);
		return;
	}
	m[0] = 0;
	cat(m, sizeof(m), "It couldn't be saved:\n", field(a, 2, wy, sizeof(wy)), ".", (char *)0);
	alert(m, "OK", NULL, NULL);
}

static void nt_save_chosen(int ok_, int drive, const char *path, int serial)
{
	struct term *t = NULL;
	unsigned long a, e;
	char loc[170];
	int i, fd;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &term_ops && ((struct term *)wins[i]->data)->serial == serial)
			t = wins[i]->data;
	if (!ok_ || !t)
		return;
	fd = open(drive < 0 ? path : "/tmp/.ntsave", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0) {
		alert(errno == EROFS ? "The " SYSNM " disk can't be changed:\nsave on the RAM disk "
		      "or a floppy." : "It couldn't be saved.", "OK", NULL, NULL);
		return;
	}
	term_all(t, &a, &e);
	term_text(t, fd, a, e);
	write(fd, "\n", 1);
	close(fd);
	if (drive < 0) {
		refresh_vol(1);
		return;
	}
	loc[0] = '@';
	loc[1] = '0' + drive;
	strncpy(loc + 2, path, sizeof(loc) - 3);
	loc[sizeof(loc) - 1] = 0;
	/* (the one there out, a Mac file can't be written over; the new one in) */
	hfs_ask(NULL, drive, "x", loc, NULL);
	hfs_ask(nt_saved, drive, "c", "/tmp/.ntsave", loc);
}
#endif

/* the front NugTerm to cols by rows, kept on the screen */
static void term_size(struct win *w, int cols, int rows)
{
	struct rect was = w_outer(w);

	int bot = SH - (DOCK_SHOWN ? DK_H : 0);	/* (above the Dock) */

	w->w = cols * TFW + TSBW;
	w->h = rows * TFH;
	if (w->x + w->w + 1 > SW)
		w->x = max(0, (SW - 1 - w->w) & ~7);
	if (w->y + w->h + grow_h(w) + 1 > bot)
		w->y = max(MBH + TOP, bot - 1 - grow_h(w) - w->h);
	term_resized(w);
	repaint(w_outer(w));
	repaint_minus(was, w_outer(w));
}

#ifdef FINDER
static void prefs_save(void);
#endif

#ifdef COLOR8
/*
 * NugTerm's Settings (its menu's Settings...): all of its choices in one
 * window -- the font's size (five), the colors, the background solid or see-through and, see-
 * through, how much (a slider: the terminals drawn again as it moves), the
 * cursor, bold, scrolling on typing, the bell. Each kept, as the menu's (nugterm=).
 */
#define NS_W	472
#define NS_BW	112		/* a choice's button */
#define NS_BX(i)	(150 + (i) * (NS_BW + 8))
#define NS_RH	30		/* a row */
#define NS_Y0	14
#define NS_TX	150		/* the slider's track */
#define NS_TW	200
enum { NR_FONT, NR_COLORS, NR_BACK, NR_SEE, NR_CURSOR, NR_BOLD, NR_JUMP, NR_BELL, NR_N };
#define NS_FW	60		/* (the font's five buttons) */
#define NS_FX(i)	(150 + (i) * (NS_FW + 4))
#define NS_H	(NS_Y0 + NR_N * NS_RH + 8)
#define NS_RY(r)	(NS_Y0 + (r) * NS_RH)

static const struct ns_row {
	const char *label, *opt[2];
	u8 *v;
	u8 val[2];			/* (each choice's value of *v) */
} ns_rows[NR_N] = {
	{ "Font size:", { NULL, NULL }, NULL, { 0, 0 } },
	{ "Colors:", { "White on Black", "Black on White" }, &nt_dark, { 1, 0 } },
	{ "Background:", { "Solid", "Translucent" }, &nt_glass, { 0, 1 } },
	{ "Transparency:", { NULL, NULL }, NULL, { 0, 0 } },
	{ "Cursor:", { "Block", "Underline" }, &nt_under, { 0, 1 } },
	{ "Bold and color:", { "Bold", "Plain" }, &nt_bold, { 1, 0 } },
	{ "When typing:", { "Scroll to end", "Stay put" }, &nt_jump, { 1, 0 } },
	{ "Bell:", { "Beep", "Silent" }, &nt_bell, { 1, 0 } },
};
static struct win *ns_win;
static int ns_held = -1, ns_drag;	/* (a button pressed: row * 2 + its choice; the knob) */

static int ns_kx(int k) { return NS_TX + k * NS_TW / 10; }

static void ns_terms(void)		/* (every terminal drawn again, as it's set now) */
{
	int c;

	for (c = 0; c < nwins; c++)
		if (wins[c]->ops == &term_ops)
			win_redraw(wins[c]);
}

static void ns_draw(struct win *w, struct rect r)
{
	int x0 = w->x, y0 = w->y, i, k, on = nt_glass;
	pix ink = on ? C_BLACK : C_SHAD;	/* (the slider grayed, solid) */

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	for (i = 0; i < NR_N; i++) {
		const struct ns_row *n = &ns_rows[i];
		int by = y0 + NS_RY(i);

		if (i == NR_FONT) {	/* (five sizes, the font's) */
			text(x0 + 12, by + (SBTN_H - font_h) / 2, n->label, BLACK);
			for (k = 0; k < NT_FONTS; k++) {
				int bx = x0 + NS_FX(k), in = nt_font == k || ns_held == 100 + k;
				const char *l = nt_fonts[k].name;

				fill(bx, by, bx + NS_FW, by + SBTN_H, in ? BLACK : WHITE);
				rect(bx, by, NS_FW, SBTN_H, BLACK);
				text(bx + (NS_FW - str_w(l)) / 2, by + (SBTN_H - font_h) / 2, l, in ? WHITE : BLACK);
			}
			continue;
		}
		if (!n->v) {
			int kx = x0 + ns_kx(nt_see), ty = by + 8;

			text_ink(x0 + 12, by + (SBTN_H - font_h) / 2, n->label, ink);
			fill_c(x0 + NS_TX, ty - 2, x0 + NS_TX + NS_TW, ty + 2, on ? C_SHAD : C_LITE);
			rect_c(x0 + NS_TX, ty - 2, NS_TW, 4, ink);
			for (k = 0; k <= 10; k++)
				fill_c(x0 + ns_kx(k), ty + 5, x0 + ns_kx(k) + 1, ty + 8, ink);
			fill_c(kx - 5, ty - 7, kx + 6, ty + 4, on ? C_FACE : C_LITE);
			rect_c(kx - 5, ty - 7, 11, 11, ink);
			if (on)
				bevel(kx - 4, ty - 6, kx + 5, ty + 3, 0);
			text_ink(x0 + NS_TX + NS_TW + 10, by + (SBTN_H - font_h) / 2,
				 nt_see < 4 ? "Less" : nt_see < 8 ? "Some" : "More", ink);
			continue;
		}
		text(x0 + 12, by + (SBTN_H - font_h) / 2, n->label, BLACK);
		for (k = 0; k < 2; k++) {
			int bx = x0 + NS_BX(k), in = *n->v == n->val[k] || ns_held == i * 2 + k;

			fill(bx, by, bx + NS_BW, by + SBTN_H, in ? BLACK : WHITE);
			rect(bx, by, NS_BW, SBTN_H, BLACK);
			text(bx + (NS_BW - str_w(n->opt[k])) / 2, by + (SBTN_H - font_h) / 2, n->opt[k],
			     in ? WHITE : BLACK);
		}
	}
}

/* the button at x, y (in the window): row * 2 + its choice, or -1 */
static int ns_button(int x, int y)
{
	int i, k;

	for (k = 0; k < NT_FONTS; k++)
		if (x >= NS_FX(k) && x < NS_FX(k) + NS_FW && y >= NS_RY(NR_FONT) && y < NS_RY(NR_FONT) + SBTN_H)
			return 100 + k;
	for (i = 0; i < NR_N; i++)
		for (k = 0; k < 2 && ns_rows[i].v; k++)
			if (x >= NS_BX(k) && x < NS_BX(k) + NS_BW && y >= NS_RY(i) && y < NS_RY(i) + SBTN_H)
				return i * 2 + k;
	return -1;
}

static void ns_at(struct win *w, int x)
{
	int k = ((x - w->x - NS_TX) * 10 + NS_TW / 2) / NS_TW;

	k = k < 0 ? 0 : k > 10 ? 10 : k;
	if (k != nt_see) {
		nt_see = k;
		term_shades();
		win_redraw(w);
		ns_terms();		/* (as it moves) */
	}
}

static void ns_click(struct win *w, int x, int y, int dbl)
{
	int ty = NS_RY(NR_SEE) + 8;

	(void)dbl;
	if ((ns_held = ns_button(x, y)) >= 0) {
		win_redraw(w);
		return;
	}
	if (nt_glass && x >= NS_TX - 8 && x < NS_TX + NS_TW + 8 && y >= ty - 10 && y < ty + 10) {
		ns_drag = 1;
		ns_at(w, x + w->x);
	}
}

static void prefs_save(void);

/* (the font's size f: each terminal its rows and columns kept, as fit) */
static void ns_font(int f)
{
	int c;

	nt_font = f;
	for (c = 0; c < nwins; c++)
		if (wins[c]->ops == &term_ops) {
			struct win *w = wins[c];
			struct term *t = w->data;

			w->minw = 20 * TFW + TSBW;
			w->minh = 4 * TFH;
			term_size(w, min(t->cols, nt_max_cols()), min(t->rows, nt_max_rows()));
		}
	prefs_save();
}

static void ns_up(struct win *w, int x, int y)
{
	int b = ns_held;

	if (ns_drag) {
		ns_drag = 0;
		ns_at(w, x);
		prefs_save();
		return;
	}
	ns_held = -1;
	if (b >= 100 && ns_button(x - w->x, y - w->y) == b) {
		if (b - 100 != nt_font)
			ns_font(b - 100);
	} else if (b >= 0 && ns_button(x - w->x, y - w->y) == b) {
		const struct ns_row *n = &ns_rows[b / 2];

		if (*n->v != n->val[b & 1]) {
			*n->v = n->val[b & 1];
			prefs_save();
			ns_terms();
		}
	}
	win_redraw(w);
}

static void ns_tick(struct win *w)
{
	if (ns_drag && button)
		ns_at(w, mx);
}

static void ns_key(struct win *w, const char *k, int n)
{
	if (n == 1 && (k[0] == 'W' - '@' || k[0] == 'Q' - '@' || k[0] == 033))
		win_close(w);
}

static void ns_close(struct win *w)
{
	(void)w;
	ns_win = NULL;
	ns_held = -1;
	ns_drag = 0;
}

static const struct win_ops ns_ops = { ns_draw, ns_key, ns_close, ns_click, ns_tick, NULL, ns_up,
	.app = "NugTerm" };

static void term_settings(void)
{
	if (ns_win) {
		win_raise(ns_win);
		return;
	}
	ns_win = new_win(NS_W, NS_H, "NugTerm Settings", &ns_ops);
	if (!ns_win)
		return;
	center_new(ns_win);
	win_add(ns_win);
}
#endif

static void term_item(int i)
{
	struct win *w = front();
	struct term *t;
	int fd, c, n;
	char b[256];

	if (i == TI_NEW) {
		new_terminal();
		return;
	}
#ifdef COLOR8
	if (i == TI_PREFS) {
		term_settings();
		return;
	}
#endif
	if (i == TI_BELL || i == TI_UNDER || i == TI_JUMP || i == TI_DARK || i == TI_BOLD ||
	    i == TI_GLASS) {
		u8 *o = i == TI_BELL ? &nt_bell : i == TI_UNDER ? &nt_under : i == TI_JUMP ? &nt_jump :
			i == TI_DARK ? &nt_dark : i == TI_BOLD ? &nt_bold : &nt_glass;

		*o = !*o;
		if (i == TI_DARK || i == TI_BOLD || i == TI_GLASS)	/* (each terminal: all of
									 * it, now) */
			for (c = 0; c < nwins; c++)
				if (wins[c]->ops == &term_ops)
					win_redraw(wins[c]);
		if (i == TI_UNDER)		/* (the cursors, as they are now) */
			for (c = 0; c < nwins; c++)
				if (wins[c]->ops == &term_ops) {
					t = wins[c]->data;
					term_dirty(t, t->cy);
					term_flush(wins[c]);
				}
#ifdef FINDER
		prefs_save();
#endif
		return;
	}
	if (!w || w->ops != &term_ops)
		return;
	t = w->data;
	switch (i) {
	case TI_CLOSE:
		try_close(w);
		break;
	case TI_COPYSCR:		/* the screen's text, its lines' trailing spaces off */
	case TI_COPY:
		if ((fd = open("/tmp/.clipboard", O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0)
			return;
		if (i == TI_COPY)
			term_text(t, fd, min(t->anchor, t->cur), max(t->anchor, t->cur));
		else {
			term_text(t, fd, t->sb_total * 128, (t->sb_total + t->rows - 1) * 128 + TCOLS);
			write(fd, "\n", 1);
		}
		close(fd);
		break;
	case TI_PASTE:
		if ((fd = open("/tmp/.clipboard", O_RDONLY)) < 0)
			return;
		if (t->view && nt_jump)
			term_view_to(w, 0);
		while ((n = read(fd, b, sizeof(b))) > 0) {	/* (typed: newlines as Return) */
			for (c = 0; c < n; c++)
				if (b[c] == '\n')
					b[c] = '\r';
			write(t->fd, b, n);
		}
		close(fd);
		break;
	case TI_ALL:
		sel_clear(t);
		term_all(t, &t->anchor, &t->cur);
		t->sel_on = t->anchor != t->cur;
		sel_dirty(t);
		term_flush(w);
		break;
#ifdef EDITOR
	case TI_SAVE:
		file_dialog(1, "NugTerm Text", nt_save_chosen, t->serial);
		break;
#endif
	case TI_SIZE1:
	case TI_SIZE2:
	case TI_SIZE3:
		term_size(w, i == TI_SIZE3 ? nt_max_cols() : min(80, nt_max_cols()),
			  i == TI_SIZE1 ? min(24, nt_max_rows()) : i == TI_SIZE2 ? min(20, nt_max_rows()) :
			  nt_max_rows());
		break;
	case TI_RESET:			/* (its own state: an escape sequence half in) */
		t->esc = t->npar = t->attr = 0;
		term_modes_reset(t);
		/* fall through */
	case TI_CLEAR:
		sel_clear(t);
		term_clear(w);
		term_view_to(w, 0);
		term_flush(w);
		break;
	case TI_CLEARSB:
		sel_clear(t);
		t->nsb = t->sb_used = t->sb_tail = 0;
		t->view = 0;
		d_dirty(t, 0, t->rows);
		term_flush(w);
		break;
	}
}
#endif

static struct win *aw_find(struct appc *c, int id)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->c == c &&
		    ((struct awin *)wins[i]->data)->id == id)
			return wins[i];
	return NULL;
}

static int fld(const u8 *m, int i) { return (short)(m[4 + 2 * i] << 8 | m[5 + 2 * i]); }

/* an app's window's x as it asked, on a byte (aw_draw copies its picture
 * bytes whole: VisualLua's Toolbox at 337 was drawn at 336, over its left
 * edge, and what was drawn again beside it a pixel off -- until a drag put
 * it on one), on the screen */
static int asked_x(struct win *w, int x)
{
	int hi = (SW - w->w - 1) & ~7;

	x = (x + 4) & ~7;
	return hi < 8 ? max(0, hi) : max(8, min(x, hi));
}

static void aw_open(struct appc *c, int id, const u8 *m, int len)
{
	struct win *w;
	struct awin *a;
	char t[32];
	int n = len - 10, ww = fld(m, 0), hh = fld(m, 1);

#ifdef APPDISK
	if (c == launch_app)
		launch_wait_done();
#endif

	if (id < 1 || id > NP_MAXWIN || aw_find(c, id))
		return;
	if (nwins >= MAXWIN) {		/* (told, not left waiting for it) */
		alert("There are too many windows open.\nClose one, then try again.", "OK", NULL, NULL);
		app_send(c, NE_CLOSED, id, NULL, 0, NULL, 0);
		return;
	}
	if (n > 31)
		n = 31;
	memcpy(t, m + 10, n > 0 ? n : 0);
	t[n > 0 ? n : 0] = 0;
	ww = max(40, min(ww, SW - 4));
	hh = max(20, min(hh, SH - MBH - TOP - 4));
	w = new_win(ww, hh, t, &aw_ops);
	a = calloc(1, sizeof(*a));
	if (!w || !a) {
		free(w);
		free(a);
		return;
	}
	a->c = c;
	a->id = id;
	a->dirty = R(0, 0, 0, 0);
	w->data = a;
	c->opened = 1;
	if (app_icon(c->name) >= 0)	/* (its own, minimized) */
		w->icon = app_icon(c->name);
	w->flags = WF_KEYS | (fld(m, 2) & NPF_GROW ? (fld(m, 2) & NPF_OWN_GROW ? WF_OWNGROW : WF_GROW) : 0) |
		   (fld(m, 2) & NPF_ASK_CLOSE ? WF_ASKCLOSE : 0);
	w->minw = 60;
	w->minh = 30;
	a->direct = (fld(m, 2) & NPF_DIRECT) && (fld(m, 2) & NPF_REDRAWS);
	a->noptr = (fld(m, 2) & NPF_NOPTR) != 0;	/* (no pointer: it may capture the mouse) */
	a->moves = (fld(m, 2) & NPF_MOVES) != 0;
	a->mlx = a->mly = -32768;
	if (!(fld(m, 2) & NPF_REDRAWS) && aw_pic(w) < 0) {
		free(a);
		free(w);
		return;
	}
	if (c->place_id == id) {	/* (where the app asked: on the screen) */
		w->x = asked_x(w, c->place_x);
		w->y = max(MBH + TOP, min(c->place_y, SH - w->h - grow_h(w) - 1));
		c->place_id = 0;
	} else
		center_new(w);
#ifdef APPMENUS
	if ((fld(m, 2) & NPF_ZOOMED) && (w->flags & (WF_GROW | WF_OWNGROW))) {
		/* (opened maximized: as Maximize makes it, before it's drawn --
		 * where it was asked for kept for Restore Size) */
		w->zx = w->x, w->zy = w->y, w->zw = w->w, w->zh = w->h;
		w->x = 0;
		w->y = MBH + TOP;
		w->w = SW;
		w->h = SH - w->y - grow_h(w) - 1 - (DOCK_SHOWN ? DK_H : 0);
		w->zoomed = 1;
		aw_resized(w);		/* (its picture that size; NE_SIZE to the app) */
	}
#endif
	win_add(w);
}

/* (the 1-bit desktop: a color of the color Macs' palette, black or white) */
static int pix8_dark(int i)
{
	int j = i < 128 ? i : 255 - i, l;

	if (j < 16)
		l = (j & 8 ? 0x55 : 0) + (j & 7 ? 0x55 : 0);
	else if (j < 20)
		l = 0x30;
	else
		l = ((j - 20) / 36 * 51 * 3 + (j - 20) / 6 % 6 * 51 * 6 + (j - 20) % 6 * 51) / 10;
	if (i != j)
		l = 255 - l;
	return l < 128;
}

/*
 * One command, drawn where fb, stride, surf_w and clip say, its coordinates
 * (the window's) moved by ox, oy; what it changed, in the window's terms.
 */
static struct rect aw_do(struct win *w, int op, const u8 *m, int len, int ox, int oy)
{
	struct rect ch = R(0, 0, 0, 0);

	switch (op) {
	case NP_FILL: {
		int p = fld(m, 4);

		ch = R(fld(m, 0), fld(m, 1), fld(m, 2), fld(m, 3));
		if (p == 5 && len >= 14 + 8) {	/* a pattern of the app's (its 8 bytes after) */
			fill_pat = m + 14;
			fill_ox = ch.x0 + ox;
			fill_oy = ch.y0 + oy;
			fill(ch.x0 + ox, ch.y0 + oy, ch.x1 + ox, ch.y1 + oy, PAT);
			break;
		}
		if (p == 6 && len >= 14 + 1) {	/* a color (the color Macs' palette's) */
#ifdef COLOR8
			fill_c(ch.x0 + ox, ch.y0 + oy, ch.x1 + ox, ch.y1 + oy, m[14]);
#else
			fill(ch.x0 + ox, ch.y0 + oy, ch.x1 + ox, ch.y1 + oy, pix8_dark(m[14]) ? BLACK : WHITE);
#endif
			break;
		}
		fill(ch.x0 + ox, ch.y0 + oy, ch.x1 + ox, ch.y1 + oy,
		     p == 1 ? BLACK : p == 2 ? GRAY : p == 3 ? INVERT : p == 4 ? DIM : WHITE);
		break;
	}
	case NP_PIX8: {			/* a picture in color: cut to the clip */
		int x = fld(m, 0), y = fld(m, 1), pw = fld(m, 2), ph = fld(m, 3), r, c;
		const u8 *px = m + 12;

		if (pw <= 0 || ph <= 0 || 12 + (long)pw * ph > len)
			break;
		ch = R(x, y, x + pw, y + ph);
		x += ox, y += oy;
		for (r = max(0, clip.y0 - y); r < ph && y + r < clip.y1; r++) {
			int c0 = max(0, clip.x0 - x), c1 = min(pw, clip.x1 - x);

#ifdef COLOR8
			if (c1 > c0)
				scr_cpy(fb[(y + r) * stride].p + x + c0, px + r * pw + c0, c1 - c0);
#else
			for (c = c0; c < c1; c++) {
				int xx = x + c;
				pixb *d = &fb[(y + r) * stride + (xx >> 3)];

				b_put(d, 0x80 >> (xx & 7), pix8_dark(px[r * pw + c]) ? 0xff : 0);
			}
#endif
			(void)c;
		}
		break;
	}
#ifdef COLOR8
	case NP_BUTTON: {		/* an app's push button, drawn as ours */
		int x = fld(m, 0), y = fld(m, 1), bw = fld(m, 2), bh = fld(m, 3), how = fld(m, 4);
		int n = len - 14;
		char t[104];

		if (bw <= 0 || bh <= 0 || n < 0)
			break;
		if (n > 100)
			n = 100;
		memcpy(t, m + 14, n);
		t[n] = 0;
		ch = R(x - 4, y - 4, x + bw + 4, y + bh + 4);
		rbutton(x + ox, y + oy, bw, bh, t, how & 1, how & 2, how & 4);
		break;
	}
#endif
	case NP_FRAME:
		ch = R(fld(m, 0), fld(m, 1), fld(m, 2), fld(m, 3));
		if (!r_empty(ch))
			rect(ch.x0 + ox, ch.y0 + oy, ch.x1 - ch.x0, ch.y1 - ch.y0, BLACK);
		break;
	case NP_TEXT: {
		int x = fld(m, 0), y = fld(m, 1), font = fld(m, 2), col = fld(m, 3), n = len - 12;
		const char *s = (const char *)m + 12;

		if (n <= 0)
			break;
		if (font == 1) {
			ch = R(x, y, x + FW * n, y + FH);
			x += ox;
			if (col >= 2)
				frow(x, y + oy, s, n, col == 3);
			else
				gtext(x, y + oy, s, n, col);	/* (transparent) */
		} else {
			text_n(x + ox, y + oy, s, n, col ? BLACK : WHITE);
			ch = R(x, y, x + text_w(s, n) + 16, y + font_h);
		}
		break;
	}
	case NP_BITS: {
		int bw = fld(m, 2), bh = fld(m, 3), words = (bw + 15) / 16;

		if (bw <= 0 || bh <= 0 || 14 + bh * words * 2 > len)
			break;
		ch = R(fld(m, 0), fld(m, 1), fld(m, 0) + bw, fld(m, 1) + bh);
		blit(ch.x0 + ox, ch.y0 + oy, bw, bh, (const u16 *)(m + 14), fld(m, 4) & 3);
		break;
	}
	case NP_SCROLL: {
		struct rect r = r_and(R(fld(m, 0) + ox, fld(m, 1) + oy, fld(m, 2) + ox, fld(m, 3) + oy), clip);
		int dx = fld(m, 4) & ~7, dy = fld(m, 5), y, bx0, bx1;

		/* the part of r that stays in r, moved */
		struct rect s = r_and(R(r.x0 - dx, r.y0 - dy, r.x1 - dx, r.y1 - dy), r);

		ch = R(r.x0 - ox, r.y0 - oy, r.x1 - ox, r.y1 - oy);
		if (r_empty(s))
			break;
#ifdef AMIGA
		if (rom_gfx && fb == scr_fb && stride == STRIDE) {
			rom_copy(&rom_scr, s.x0, s.y0, &rom_scr, s.x0 + dx, s.y0 + dy,
				 s.x1 - s.x0, s.y1 - s.y0);
			break;
		}
#endif
		bx0 = s.x0 >> 3;
		bx1 = (s.x1 + 7) >> 3;
		{
			/* (whole bytes moved: the pixels of the end bytes outside r
			 * -- a text's border, the scroll bar beside it, its thumb --
			 * kept where they were, not moved with the rest) */
			u8 lm = (u8)(0xff00 >> (s.x0 & 7)), rm = s.x1 & 7 ? (u8)(0xff >> (s.x1 & 7)) : 0;
			int step = dy <= 0 ? 1 : -1;

			for (y = dy <= 0 ? s.y0 : s.y1 - 1; dy <= 0 ? y < s.y1 : y >= s.y0; y += step) {
				pixb *d = fb + (y + dy) * stride + bx0 + dx / 8, l = d[0], rr = d[bx1 - bx0 - 1];

				memmove(d, fb + y * stride + bx0, (bx1 - bx0) * sizeof(pixb));
				if (lm)
					b_cpy(&d[0], &l, lm);
				if (rm)
					b_cpy(&d[bx1 - bx0 - 1], &rr, rm);
			}
		}
		break;
	}
	}
	return r_and(ch, R(0, 0, w->w, w->h));
}

/* the parts of w's content nothing covers (the windows in front, an open
 * menu), on the screen: how many (at most lim; -1: too many) */
static struct rect menu_rect(void);

static int aw_visible(struct win *w, struct rect *out, int lim)
{
	int i, j, k, n = 1, me = -1;

	for (i = 0; i < nwins; i++)
		if (wins[i] == w)
			me = i;
	if (me < 0 || w->tile)
		return 0;
	out[0] = r_and(w_content(w), R(0, MBH, SW, SH));
	for (i = me + 1; i <= nwins + 1 && n; i++) {
		struct rect o, next[16];
		int m = 0;

		if (i < nwins) {
			if (wins[i]->tile)
				continue;
			o = w_outer(wins[i]);
		} else if (i == nwins + 1) {	/* (the front buttons' box, while it's up:
						 * over everything -- no app draws there,
						 * none's leased under it) */
#ifdef SND_PANEL
			if (!osd_until)
				break;
			o = osd_rect();
#else
			break;
#endif
		} else if (open_menu >= 0)
			o = menu_rect();
#ifdef SND_PANEL
		else if (vol_open && i == nwins)
			o = vol_rect();
#endif
		else
			continue;
		for (j = 0; j < n; j++) {
			struct rect L = out[j], c = r_and(L, o);
			int y0, y1;

			if (r_empty(c)) {
				if (m < 16)
					next[m++] = L;
				continue;
			}
			if (m + 4 > 16)
				return -1;	/* (too many pieces: ask for it again) */
			y0 = max(L.y0, o.y0);
			y1 = min(L.y1, o.y1);
			if (L.y0 < o.y0)
				next[m++] = R(L.x0, L.y0, L.x1, o.y0);
			if (L.y1 > o.y1)
				next[m++] = R(L.x0, o.y1, L.x1, L.y1);
			if (L.x0 < o.x0)
				next[m++] = R(L.x0, y0, o.x0, y1);
			if (L.x1 > o.x1)
				next[m++] = R(o.x1, y0, L.x1, y1);
		}
		for (k = 0; k < m && k < lim; k++)
			out[k] = next[k];
		n = min(m, lim);
	}
	return n;
}

static struct win *drawing_for;		/* (its own commands: its lease kept) */

/* one command: into the window's picture (shown later, dirty), or (no
 * picture: NUG_REDRAWS) onto the screen, into each part that shows */
static void aw_cmd(struct win *w, int op, const u8 *m, int len)
{
	struct awin *a = w->data;
	pixb *ofb = fb;
	int ost = stride, osw = surf_w;
	struct rect oc = clip, ch, part[16];
	int n, i;

	if (!a->pic) {
		n = quiet() ? -1 : aw_visible(w, part, 16);
#ifdef COLOR8
		if (n >= 0) {
			int sy = aw_strip(w);

			if (sy >= 0) {	/* (the rows under the Dock: drawn aside) */
				struct rect S = R(w->x, w->y + sy, w->x + w->w, w->y + w->h), t[MAXR];

				memcpy(t, part, n * sizeof(t[0]));
				n = r_less(t, n, S);
				if (n > 16)
					n = -1;
				else
					memcpy(part, t, n * sizeof(t[0]));
				if (op == NP_SCROLL)	/* (its pixels there not all here: again) */
					aw_expose(a, R(0, sy, w->w, w->h));
				else if (a->dpic) {
					fb = a->dpic - (long)sy * a->dstride;
					stride = a->dstride;
					surf_w = w->w;
					clip = R(0, sy, w->w, w->h);
					ch = r_and(aw_do(w, op, m, len, 0, 0), clip);
					fb = ofb;
					stride = ost;
					surf_w = osw;
					clip = oc;
					if (!r_empty(ch))
						a->ddirty = r_empty(a->ddirty) ? ch :
							R(min(a->ddirty.x0, ch.x0), min(a->ddirty.y0, ch.y0),
							  max(a->ddirty.x1, ch.x1), max(a->ddirty.y1, ch.y1));
				}
			}
		}
#endif
#ifndef APPDISK	/* (the shell disk: no app of several windows, the whole asked for) */
		if (n < 0 || (op == NP_SCROLL && (n != 1 || !r_eq(part[0], w_content(w))))) {
#else
		if (n < 0) {
#endif
			/* (a menu, a window being moved: drawn again later, by the app) */
			aw_expose(a, R(0, 0, w->w, w->h));
			return;
		}
#ifdef APPDISK
		if (op == NP_SCROLL && (n != 1 || !r_eq(part[0], w_content(w)))) {
			/*
			 * Partly covered: each part that shows scrolled in itself,
			 * and the strip at its edge that should have come from
			 * outside it (from under the window over it) drawn again by
			 * the app; an expose already asked for moved with the rest.
			 * (The whole window asked for, as it was: an app's window
			 * under another of its own drawn again for every line.)
			 */
			int dx = fld(m, 4) & ~7, dy = fld(m, 5);
			struct rect sr = R(fld(m, 0) + w->x, fld(m, 1) + w->y, fld(m, 2) + w->x,
					   fld(m, 3) + w->y);

			if (!r_empty(a->expose))
				a->expose = r_and(R(min(a->expose.x0, a->expose.x0 + dx),
						    min(a->expose.y0, a->expose.y0 + dy),
						    max(a->expose.x1, a->expose.x1 + dx),
						    max(a->expose.y1, a->expose.y1 + dy)),
						  R(0, 0, w->w, w->h));
			drawing_for = w;
			for (i = 0; i < n; i++) {
				struct rect d = r_and(part[i], sr), b;

				if (r_empty(d))
					continue;
				clip = part[i];
				ptr_hide_r(part[i]);
				aw_do(w, op, m, len, w->x, w->y);
				b = dy < 0 ? R(d.x0, max(d.y0, d.y1 + dy), d.x1, d.y1) :
				    R(d.x0, d.y0, d.x1, min(d.y1, d.y0 + dy));
				if (dy && !r_empty(b))
					aw_expose(a, R(b.x0 - w->x, b.y0 - w->y, b.x1 - w->x, b.y1 - w->y));
				b = dx < 0 ? R(max(d.x0, d.x1 + dx), d.y0, d.x1, d.y1) :
				    R(d.x0, d.y0, min(d.x1, d.x0 + dx), d.y1);
				if (dx && !r_empty(b))
					aw_expose(a, R(b.x0 - w->x, b.y0 - w->y, b.x1 - w->x, b.y1 - w->y));
			}
			drawing_for = NULL;
			clip = oc;
			return;
		}
#endif
		drawing_for = w;
		for (i = 0; i < n; i++) {
			clip = part[i];
			ptr_hide_r(part[i]);
			aw_do(w, op, m, len, w->x, w->y);
		}
		drawing_for = NULL;
		clip = oc;
		/* (the pointer shown again once, by the main loop when the batch is
		 * done: shown after each command it was drawn hundreds of times) */
		return;
	}
	fb = a->pic;
	stride = a->pstride;
	surf_w = w->w;
	clip = R(0, 0, w->w, w->h);
	ch = aw_do(w, op, m, len, 0, 0);
	fb = ofb;
	stride = ost;
	surf_w = osw;
	clip = oc;
	if (r_empty(ch))
		return;
	a->dirty = r_empty(a->dirty) ? ch : R(min(a->dirty.x0, ch.x0), min(a->dirty.y0, ch.y0),
					       max(a->dirty.x1, ch.x1), max(a->dirty.y1, ch.y1));
}

static void app_ended(struct appc *c, int st);

static struct appc *full_c;		/* (the app the screen's lent to: below) */
static void full_off(void);

static void app_gone(struct appc *c)
{
	int i;

#ifdef APPDISK
	if (c == launch_app)
		launch_wait_done();
#endif

	fd_unwatch(c->in);
	close(c->in);
	close(c->out);
	c->in = c->out = -1;
	if (full_c == c)		/* (the screen it had: back) */
		full_off();
#if !defined(MACPLUS) || defined(SE30)
	if (!r_empty(c->late) || !r_empty(c->late_rep)) {	/* (gone with no answer:
								 * what it drew there) */
		struct rect r = lease_or(c->late, c->late_rep);

		c->late = c->late_rep = R(0, 0, 0, 0);
		repaint(r);
	}
#endif
	for (i = nwins - 1; i >= 0; i--)
		if (i < nwins && wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->c == c) {
			((struct awin *)wins[i]->data)->c = NULL;
			win_close(wins[i]);
		}
	if (c->run[0])
		unlink(c->run);
	c->run[0] = 0;
	c->was = c->pid;		/* (how it ended: app_reaped, when it's reaped) */
	c->pid = 0;
#ifdef MACPLUS
	if (kc)				/* (its hold on the kernel's pointer, if it went
					 * holding it: the pointer frozen else) */
		kc->busy = kc_held;
#endif
	free(c->buf);
	c->buf = NULL;
#ifdef APPMENUS
	free(c->menus);
	c->menus = NULL;
	c->menus_len = 0;
	c->menus_gen++;
#endif
	/* (last: short of memory, it may be tried again at once, and here --
	 * its new buffer freed, were it before, and then read into at 0; PR
	 * #17's, from wr) */
	if (c->reaped) {		/* (reaped already: told now) */
		c->reaped = 0;
		c->was = 0;
		app_ended(c, c->st);
	}
}

/* an app that ended: if it ended badly, say how */
static void app_ended(struct appc *c, int st)
{
	const char *why = NULL;
	char m[120];

	if (c->forced)			/* (Force Quit's: as asked -- nothing to tell) */
		st = 0;
	c->forced = 0;
	if (WIFSIGNALED(st) && WTERMSIG(st) != SIGTERM && !c->opened
#ifdef SE30
	    && WTERMSIG(st) == SIGKILL	/* (with an MMU: any other a crash) */
#endif
	   )
		/* (killed before it had a window: its start, out of memory --
		 * an exec past its point of no return that found no room) */
		why = "couldn't start: there isn't enough memory.\nQuit another app, then try again.";
	else if (WIFSIGNALED(st))
		why = WTERMSIG(st) == SIGKILL ? "quit: there wasn't enough memory." :
		      WTERMSIG(st) == SIGTERM ? NULL :
		      WTERMSIG(st) == SIGSEGV ? "quit unexpectedly (it crashed: memory it may not touch)." :
		      WTERMSIG(st) == SIGBUS ? "quit unexpectedly (it crashed: a bus error)." :
		      WTERMSIG(st) == SIGILL ? "quit unexpectedly (it crashed: a bad instruction)." :
		      "quit unexpectedly (it crashed).";
	else if (WIFEXITED(st) && WEXITSTATUS(st) == 127)
		why = "couldn't start: there isn't enough memory.\nQuit another app, then try again.";
	else if (WIFEXITED(st) && WEXITSTATUS(st) && !c->opened)
		why = "couldn't open: there may not be enough memory.";
#ifdef APPDISK
	/* (short of memory at its start: the kept copies but its own deleted,
	 * and tried again, once -- even with none to delete: on the real Lisa
	 * a first start from the ProFile could find no room where a second,
	 * moments later, did) */
	if (why && !c->opened && strstr(why, "memory") && c->pfloc[0] && !c->retried) {
		char loc[80], arg[170], name[24];

		pfc_free_unused(c->exe);
		menu_pics_free();
		strcpy(loc, c->pfloc);
		strcpy(arg, c->pfarg);
		strcpy(name, c->name);
		c->pfloc[0] = 0;
		pf_run(loc, name, arg[0] ? arg : NULL);
		run_retry = 1;
		if (last_app)
			last_app->retried = 1;
		return;
	}
	if (why && strstr(why, "memory")) {
		pfc_free_unused(NULL);
		menu_pics_free();
	} else if (!c->pid && !c->was)
		pfc_trim();
#endif
	if (why) {
		m[0] = 0;
		cat(m, sizeof(m), "\"", c->name, "\" ", why, (char *)0);
		alert(m, "OK", NULL, NULL);
	}
}

/* an app's process reaped: told now if its pipes have gone, else when
 * they do (app_gone) */
static void app_reaped(pid_t p, int st)
{
	int i;

	for (i = 0; i < NAPPC; i++) {
		struct appc *c = &appcs[i];

		if (c->was && c->was == p) {
			c->was = 0;
			app_ended(c, st);
		} else if (c->pid == p) {
			c->reaped = 1;
			c->st = st;
		}
	}
}

/*
 * A game's own mouse (NP_CAPTURE): while its window is in front, leased
 * and wants no pointer (Bricks in play), the app reads /dev/input/mice
 * itself and the desktop doesn't at all -- each report had woken it, and
 * the switches to it and back were most of what a moving mouse cost a
 * game. Taken back (and the app told) as soon as the window isn't so any
 * more: another in front (Command-M, Command-Q, a launch), the lease
 * gone, the window closed. Given back, the pointer is where the game left
 * it; the reports the desktop didn't read meanwhile are dropped. Not on
 * the Plus (its kernel moves the pointer itself).
 */
static struct win *cap_win;		/* the window whose app reads the mouse */
/*
 * The whole screen lent to an app (NP_FULL: a game's full screen, on the
 * Plus its two screens, page flipping): the desktop draws meanwhile into
 * full_shadow, a copy of the screen (scr_fb and fb pointed there), so what
 * it shows when it's given back is all up to date, put back at once -- no
 * pointer, no other app drawing on the screen itself, the mouse not read.
 */
static pixb *full_real, *full_shadow;
static int fb_fd = -1;			/* (/dev/fb0: the screen shown, the main one) */
static int cap_drain;			/* (the reports left meanwhile: to drop) */

static void pointer_to(int x, int y, int b);

static int cap_ok(struct win *w)	/* (still in front, leased) */
{
	struct awin *a;

	if (!nwins || wins[nwins - 1] != w || w->ops != &aw_ops)
		return 0;
	a = w->data;
	return a->c && a->leased;	/* (not only a game with no pointer: Solitaire,
					 * a card being dragged -- the card the pointer
					 * meanwhile, each blank's move its own) */
}

static void capture_end(int x, int y, int tell)
{
	struct win *w = cap_win;
	int i;

	cap_win = NULL;
	cap_drain = 1;
#ifdef MACPLUS
	if (kc)				/* (the kernel's pointer again: pointer_to places it) */
		kc->on = 1;
#endif
	for (i = 0; i < nwins && wins[i] != w; i++)
		;
	if (i == nwins)			/* (closed: nothing to tell) */
		return;
	if (tell && w->ops == &aw_ops && ((struct awin *)w->data)->c) {
		short f[3] = { 0, 0, 0 };

		app_send(((struct awin *)w->data)->c, NE_CAPTURE, ((struct awin *)w->data)->id,
			 f, 3, NULL, 0);
	}
	if (x >= 0)
		pointer_to(x < 0 ? 0 : x >= SW ? SW - 1 : x, y < 0 ? 0 : y >= SH ? SH - 1 : y, button);
#if !defined(MACPLUS) || defined(SE30)
	if (!ptr_on)		/* (ours, drawn again) */
		ptr_show();
#endif
}

/* each loop: taken back if its window isn't so any more */
static void capture_check(void)
{
	if (cap_win && !cap_ok(cap_win))
		capture_end(-1, -1, 1);
}

/* the screen given back (asked, or the app's gone): the main screen shown,
 * the desktop's picture on it at once, the pointer back */
static void full_off(void)
{
	struct appc *c = full_c;
	short f[1] = { 0 };

	if (!c)
		return;
	full_c = NULL;
#ifdef MACPLUS
	if (fb_fd >= 0)
		ioctl(fb_fd, _IOW('F', 0x90, int), 0);	/* (MACPLUSFB_PAGE: the main one) */
#endif
#ifdef COLOR8
	pal_put(1);			/* (ours again: a game's own colors -- DOOM's -- went in) */
#endif
	memcpy(full_real, full_shadow, STRIDE * SH * sizeof(pixb));
	fb = scr_fb = full_real;
#if defined(COLOR8) && defined(MACPLUS)
	vsh_inval(R(0, 0, SW, SH));	/* (the game's been on it) */
#endif
	free(full_shadow);
	full_shadow = NULL;
	cap_drain = 1;			/* (the mouse's reports meanwhile: dropped) */
#ifdef MACPLUS
	if (kc) {
		kc->drawn = 0;		/* (its picture of what was under it: gone) */
		kc->on = 1;
	}
#endif
	if (c->in >= 0)
		app_send(c, NE_FULL, 0, f, 1, NULL, 0);
}

static void full_msg(struct appc *c, int on)
{
	short f[1] = { 0 };
	int i;

	if (!on) {
		if (full_c == c)
			full_off();
		return;
	}
#ifdef SHADOW
	/* (the NeXT: no full screen yet -- the game plays in its window) */
	if (1) {
#else
	if (full_c || quiet() || fb != scr_fb || !(full_shadow = malloc(STRIDE * SH * sizeof(pixb)))) {
#endif
		app_send(c, NE_FULL, 0, f, 1, NULL, 0);	/* (not now) */
		return;
	}
	for (i = 0; i < nwins; i++)	/* (no other app drawing on the screen itself) */
		if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->c != c)
			lease_off(wins[i]);
	ptr_hide_r0(R(0, 0, SW, SH));
#ifdef MACPLUS
	if (kc)
		kc->on = 0;
#endif
	if (cap_win)
		capture_end(-1, -1, 1);
#ifdef APPDISK
	if (c == launch_app)		/* (full screen, no window first: it's open) */
		launch_wait_done();
#endif
	memcpy(full_shadow, scr_fb, STRIDE * SH * sizeof(pixb));
	full_real = scr_fb;
	fb = scr_fb = full_shadow;
	full_c = c;
#ifdef AMIGA
	ptr_show();
#endif
	f[0] = 1;
	app_send(c, NE_FULL, 0, f, 1, NULL, 0);
}

static void capture_msg(struct appc *c, struct win *w, int on, int x, int y)
{
	short f[3] = { 0, 0, 0 };

	if (!on) {
		if (w && cap_win == w)
			capture_end(x >= 0 ? x + w->x : -1, y + w->y, 0);
		return;
	}
	if (w && (!cap_win || cap_win == w) && cap_ok(w)) {
		struct rect *l = &((struct awin *)w->data)->lease;

		if (mx >= l->x0 && mx < l->x1 && my >= l->y0 && my < l->y1) {
			cap_win = w;
			f[0] = 1;
			f[1] = mx - w->x;
			f[2] = my - w->y;
#ifdef MACPLUS
			if (kc) {	/* (the kernel's pointer off: the game reads the mouse) */
				ptr_hide_r0(R(0, 0, SW, SH));
				kc->on = 0;
			}
#endif
#if !defined(MACPLUS) || defined(SE30)
			ptr_hide_r0(R(0, 0, SW, SH));	/* (ours off: the game's mouse) */
#ifdef AMIGA
			ptr_show();	/* (the sprite: off) */
#endif
#endif
		}
	}
	app_send(c, NE_CAPTURE, w ? ((struct awin *)w->data)->id : 0, f, 3, NULL, 0);
}

static void app_read_(struct appc *c);

/*
 * An app's batch of drawing, wholly in a few rows (a field typed in, a
 * display, a line): drawn in the band (repaint's) and put on the screen
 * in one go, not command by command -- a fill and then its text showed
 * the fill alone, a flash at each key. Its rows on the screen, or an
 * empty rect: drawn as it comes (a scroll, a window opened, anything but
 * fills, frames, text and bitmaps of windows drawn on the screen).
 */
static struct rect batch_rows(struct appc *c, int p)
{
	struct rect bb = R(0, 0, 0, 0), none = R(0, 0, 0, 0);
	int k = 0;

	while (c->n - p >= 4) {
		const u8 *m = (const u8 *)c->buf + p;
		int len = m[0] << 8 | m[1], op = m[2];
		struct win *w;
		struct rect r;

		if (len < 4 || len > NP_MAX || c->n - p < len)
			break;
		w = aw_find(c, m[3]);
		if (!w || w->tile || ((struct awin *)w->data)->pic)
			return none;
		/* (a window its app draws on itself, leased: drawn as it comes --
		 * its fills are on the screen already, only text comes here, no
		 * flash to hide; banded, the band's rows were the desktop's drawing
		 * there, its lease taken back for it, FrogSurf's whole window drawn
		 * again for its bar's text, over and over) */
		if (((struct awin *)w->data)->leased)
			return none;
		if (op == NP_FILL || op == NP_FRAME)
			r = R(fld(m, 0), fld(m, 1), fld(m, 2), fld(m, 3));
		else if (op == NP_BITS)
			r = R(fld(m, 0), fld(m, 1), fld(m, 0) + fld(m, 2), fld(m, 1) + fld(m, 3));
		else if (op == NP_TEXT && len > 12)
			r = fld(m, 2) == 1 ? R(fld(m, 0), fld(m, 1), fld(m, 0) + FW * (len - 12),
					       fld(m, 1) + FH) :
			    R(fld(m, 0), fld(m, 1), fld(m, 0) + text_w((const char *)m + 12, len - 12) + 16,
			      fld(m, 1) + font_h);
		else
			return none;
		r = r_and(R(r.x0 + w->x, r.y0 + w->y, r.x1 + w->x, r.y1 + w->y), w_content(w));
		if (!r_empty(r))
			bb = r_empty(bb) ? r : R(min(bb.x0, r.x0), min(bb.y0, r.y0),
						 max(bb.x1, r.x1), max(bb.y1, r.y1));
		k++;
		p += len;
	}
	bb = r_and(bb, R(0, 0, SW, SH));
	return k >= 2 && bb.y1 - bb.y0 <= BATCH_ROWS ? bb : none;
}

static void app_read(struct appc *c)
{
	c->reading++;
	app_read_(c);
	c->reading--;
}

/* more to read on fd, now */
static int fd_ready(int fd)
{
	struct pollfd q = { fd, POLLIN, 0 };

	return poll(&q, 1, 0) > 0 && (q.revents & POLLIN);
}

static void app_read_(struct appc *c)
{
	int n, i, p, more = 0;
	u8 *m;
	struct rect bb;

again:
	n = read(c->in, (u8 *)c->buf + c->n, NP_MAX - c->n);
	m = (u8 *)c->buf;
	if (n <= 0) {
		if (n < 0 && errno == EAGAIN)
			return;
		app_gone(c);
		return;
	}
	c->n += n;
	bb = R(0, 0, 0, 0);
	if (!banding && !quiet() && fb == scr_fb && stride == STRIDE && !NO_BANDS &&
#ifdef AMIGA
	    (band_buf = (pixb *)A500_BAND_ADDR))
#else
	    (band_buf || (band_buf = malloc(BATCH_ROWS * STRIDE * sizeof(pixb)))))
#endif
		bb = batch_rows(c, 0);
	if (!r_empty(bb)) {
		int y, bx0 = bb.x0 >> 3, bx1 = (bb.x1 + 7) >> 3;

#if defined(COLOR8) && defined(MACPLUS)
		kc_band = !!kc;		/* (the kernel's pointer left on: band_put's) */
#endif
		VSHQ(ptr_hide_r(bb));	/* (drawn in the band, put by band_put: by the copy) */
		for (y = bb.y0; y < bb.y1; y++)	/* (its columns only) */
			SCR_READ(band_buf + (y - bb.y0) * STRIDE + bx0, y, bx0, bx1);
#if defined(COLOR8) && defined(MACPLUS)
		kc_in_band(band_buf, bb, 0);
#endif
		fb = band_buf - bb.y0 * STRIDE;
#ifdef AMIGA
		rom_band_y = bb.y0;	/* (fill_rom's: an old one, and the blitter
					 * filled what's before the band, or after) */
#endif
		banding = 1;
	}
	/*
	 * The messages in turn, from where each starts (p); what's left of the
	 * last to the buffer's start once, after. (Moved there after each one,
	 * a batch of a hundred was a hundred moves of up to 2 KB: most of the
	 * desktop's time as an app drew.) Only a bitmap needs its u16s on an
	 * even address: copied to one if it isn't.
	 */
	for (p = 0;;) {
		int left = c->n - p, len;
		struct win *w;

		m = (u8 *)c->buf + p;
		len = left >= 4 ? m[0] << 8 | m[1] : 0;
		if (left >= 4 && (len < 4 || len > NP_MAX)) {
			p = c->n;		/* (lost its place) */
			break;
		}
		if (left < 4 || left < len)
			break;
		if (m[2] == NP_BITS && ((unsigned long)m & 1)) {
			static u16 *even;	/* (from the heap: not in the 32 KB block) */

			if (!even && !(even = malloc(NP_MAX))) {
				p += len;
				continue;
			}
			memcpy(even, m, len);
			m = (u8 *)even;
		}
		w = aw_find(c, m[3]);
		switch (m[2]) {
		case NP_OPEN:
			aw_open(c, m[3], m, len);
			break;
		case NP_TITLE:
			if (w) {
				int k = min(len - 4, (int)sizeof(w->title) - 1);

				memcpy(w->title, m + 4, k);
				w->title[k] = 0;
				if (!w->tile)
					repaint(w_title(w));
			}
			break;
		case NP_CLOSE:
			if (w) {
				((struct awin *)w->data)->c = NULL;	/* (not told) */
				win_close(w);
			}
			break;
		case NP_DIRECT:		/* a lease given back (0), or not wanted (2) */
			c->acks++;
#if !defined(MACPLUS) || defined(SE30)
			if (!r_empty(c->late)) {	/* (answered late: see lease_off --
							 * drawn again by leases_check) */
				c->late_rep = lease_or(c->late_rep, c->late);
				c->late = R(0, 0, 0, 0);
			}
#endif
			if (w && len >= 6 && fld(m, 0) == 2) {
				((struct awin *)w->data)->direct = 0;
				((struct awin *)w->data)->leased = 0;
			}
			break;
		case NP_FULL:		/* (the whole screen the app's, or given back) */
			full_msg(c, len >= 6 ? fld(m, 0) : 0);
			break;
		case NP_CAPTURE:	/* (the mouse the app's, or given back) */
			capture_msg(c, w, len >= 6 ? fld(m, 0) : 0,
				    len >= 10 ? fld(m, 1) : -1, len >= 10 ? fld(m, 2) : -1);
			break;
		case NP_SYNC: {		/* (what came before is drawn: say so) */
			short f[1] = { len >= 6 ? fld(m, 0) : 2 };

			app_send(c, NE_DONE, 0, f, 1, NULL, 0);
			break;
		}
		case NP_BEEP:
			sys_beep();
			break;
		case NP_RESTART:	/* (an app's Restart: "Boot into DOOM") */
#ifdef ROOMCHECK
			if (len >= 6 && fld(m, 0) == 1 && doom_arm() < 0) {
				alert("DOOM isn't on this disk.\n"
				      "It's on the hard disk once it's been built in.", "OK", NULL, NULL);
				break;
			}
#endif
			close_editors(do_restart);
			break;
		case NP_HOT:		/* (where the pointer's a hand, an I-beam) */
			if (w) {
				struct awin *a = w->data;
				int n = (len - 4) / 10;

				free(a->hot);
				a->hot = n > 0 ? malloc(n * 10) : NULL;
				a->nhot = a->hot ? n : 0;
				for (i = 0; i < 5 * a->nhot; i++)
					a->hot[i] = fld(m, i);
				ptr_pick();
			}
			break;
		case NP_MOVES:		/* (NPF_MOVES from now, or not) */
			if (w && len >= 6)
				((struct awin *)w->data)->moves = fld(m, 0) != 0;
			break;
		case NP_PLACE:		/* (the app's own place for it: on the screen) */
			if (len < 8)
				break;
			if (!w) {	/* (not open yet: it opens there) */
				c->place_id = m[3];
				c->place_x = fld(m, 0);
				c->place_y = fld(m, 1);
			} else if (!w->tile) {
				int x = asked_x(w, fld(m, 0)), y = min(fld(m, 1), SH - w->h - grow_h(w) - 1);

				y = max(y, MBH + TOP);
				if (x != w->x || y != w->y) {
					struct rect was = w_outer(w);

					move_window(w, x, y);
					/* (its shadow, past its outer edge, where it was) */
					repaint(R(was.x0, was.y0, was.x1 + 2, was.y1 + 2));
				}
			}
			break;
		case NP_MINSIZE:	/* (the smallest it may be resized to) */
			if (w && len >= 8) {
				w->minw = max(60, fld(m, 0));
				w->minh = max(30, fld(m, 1));
			}
			break;
		case NP_ROOM:		/* (an app short of memory: the kept copies) */
#ifdef APPDISK
			pfc_room();
#endif
			break;
		case NP_LAUNCH: {	/* another app opened (Settings' Wallpaper...) */
#ifdef APPDISK
			char name[300];
			int l = min(len - 4, (int)sizeof(name) - 1);

			memcpy(name, m + 4, l);
			name[l] = 0;
			if (name[0] == '/') {	/* (a path, a tab, its argument:
						 * NugMail's link in Dillo) */
				static char arg[300];
				char *t = strchr(name, '\t');

				arg[0] = 0;
				if (t) {
					*t = 0;
					SET(arg, t + 1);
				}
				if (is_app_file(name)) {
					app_arg = arg[0] ? arg : NULL;
					app_launch_wait(name);
				}
			} else
				pf_app_open(name);
#endif
			break;
		}
#ifdef APPMENUS
		case NP_MENUS: {	/* its menus, all of them (the bar's, in front) */
			int l = len - 4;
			u8 *b = l > 0 ? malloc(l) : NULL;

			free(c->menus);
			c->menus = b;
			c->menus_len = b ? l : 0;
			if (b)
				memcpy(b, m + 4, l);
			c->menus_gen++;
			break;
		}
		case NP_MENUITEM: {	/* an item's flags: on, checked */
			u8 *p = c->menus, *e = p + c->menus_len;
			int id = fld(m, 0);

			for (; p && p < e; p += p[0] == NPM_MENU ? 2 + p[1] : 5 + p[4])
				if (p[0] != NPM_MENU && (p[0] << 8 | p[1]) == id) {
					p[3] = fld(m, 1);
					c->menus_gen++;
				}
			break;
		}
#endif
		case NP_DISK: {		/* a request for the disk helper */
#ifdef MACDISK
			char req[200];
			int l = min(len - 4, (int)sizeof(req) - 1);

			memcpy(req, m + 4, l);
			req[l] = 0;
#ifdef UNIXHD
			/* (an app's "@0", the startup disk -- its settings, NugPrefs:
			 * Nugget HD, /hd: "@0:A:B" made /hd/A/B, done by unix_ask) */
			if (unix_app_ask(req, c - appcs))
				break;
#endif
#ifdef APPDISK
			/* (an app's "@0", the Lisa's ProFile: the apps disk's drive) */
			{
				char *q;

				for (q = req; (q = strstr(q, "@0")); q += 2)
					if (q == req || q[-1] == '\t')
						q[1] = '0' + pf_vol - 2;
			}
#endif
			if (!strncmp(req, "n\t@", 3)) {	/* (n @D: the disk's name, "n ok NAME" --
							 * "@0", the apps disk's, as above) */
				int v = 2 + (req[3] == '1');
				char a[48];

				a[0] = 0;
				if (v >= 2 && v < NDICONS && dicons[v].state == VS_HFS)
					cat(a, sizeof(a), "n\tok\t", dicons[v].name, (char *)0);
				else
					strcpy(a, "n\terr\tno disk");
				app_disk_k(a, c - appcs);
				break;
			}
			hfs_ask(app_disk_k, c - appcs, req, NULL, NULL);
#else
			app_disk_k("? err no disk helper here", c - appcs);
#endif
			break;
		}
		case NP_DESKPAT:	/* save, then the pattern's 8 bytes */
#if defined(EDITOR) || defined(APPDISK)
			if (len >= 4 + 2 + 8) {
#ifdef APPDISK
				if (m[4] << 8 | m[5])
					desk_save(c, m + 6);
				else
#endif
					set_desk_pattern(m + 6);
			}
#endif
			break;
		default:
			if (w)
				aw_cmd(w, m[2], m, len);
		}
		p += len;
		if (!c->buf)		/* (it went: app_gone) */
			break;
	}
	if (!r_empty(bb)) {
		banding = 0;
		fb = scr_fb;
		band_put(band_buf, bb);
#if defined(COLOR8) && defined(MACPLUS)
		kc_band = 0;
#endif
	}
#ifdef KEYLOG
	if (kl_app)
		kl_done("app");
#endif
	if (!c->buf)
		return;
	if (p) {
		memmove(c->buf, (u8 *)c->buf + p, c->n - p);
		c->n -= p;
	}
	/*
	 * More already sent: read it before what's changed goes on the screen
	 * (a scroll and the rows after it are some 16 KB, 2 KB a read: shown
	 * a read at a time, the scroll was seen before its rows, and the area
	 * put on the screen eight times).
	 */
	if (more < 16 && fd_ready(c->in)) {
		more++;
		goto again;
	}
	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->c == c) {
			struct win *w = wins[i];
			struct awin *a = w->data;

			if (!r_empty(a->dirty) && !w->tile)
				repaint(R(w->x + a->dirty.x0, w->y + a->dirty.y0, w->x + a->dirty.x1,
					  w->y + a->dirty.y1));
			a->dirty = R(0, 0, 0, 0);
#ifdef COLOR8
			if (!r_empty(a->ddirty) && !w->tile && a->dpic)	/* (under the Dock: it over them) */
				repaint(R(w->x + a->ddirty.x0, w->y + a->ddirty.y0, w->x + a->ddirty.x1,
					  w->y + a->ddirty.y1));
			a->ddirty = R(0, 0, 0, 0);
#endif
		}
}

/*
 * Leases: an app's NPF_DIRECT window draws on the screen itself (the SDK
 * maps /dev/fb0), with no round trip a frame, while its content is wholly
 * there with nothing over it -- in front, no menu open, nothing dragged.
 * (The Plus: the kernel draws the pointer, and keeps it out of the leased
 * window -- kc's lx0..ly1 -- where the app draws it itself.)
 * Anything the desktop is to draw over it (ptr_hide_r, before any drawing:
 * scr_touch) takes the lease back first, and waits (a little) for the app
 * to say it has stopped. The pointer isn't drawn over a leased window.
 */
#if !defined(MACPLUS) || defined(SE30)
/* (the pointer's ours, drawn by this loop: frozen while it waits -- and an
 * answer later than this is put right when it comes, c->late) */
#define LEASE_WAIT	80		/* ms for the app's answer, at most */
#else
#define LEASE_WAIT	300		/* ms for the app's answer, at most */
#endif

#if !defined(MACPLUS) || defined(SE30)
static struct rect lease_or(struct rect a, struct rect b)
{
	return r_empty(a) ? b : R(min(a.x0, b.x0), min(a.y0, b.y0), max(a.x1, b.x1), max(a.y1, b.y1));
}
#endif

static void lease_off(struct win *w)
{
	struct awin *a = w->data;
	struct appc *c = a->c;
	short f[1] = { 0 };
	long long until;
	int acks;

	if (!a->leased)
		return;
	AWT("%lld lease off win %d\n", now_ms(), a->id);
	a->leased = 0;
#if defined(COLOR8) && defined(MACPLUS)
	vsh_inval(a->lease);		/* (what its app drew: not in the copy) */
#endif
#ifdef MACPLUS
	if (kc && (!c || c->in < 0 || c->reading)) {
		ptr_hide_r0(R(0, 0, SW, SH));
		kc->lx0 = kc->lx1 = 0;
	}
#endif
	if (!c || c->in < 0)
		return;
	acks = c->acks;
	app_send(c, NE_DIRECT, a->id, f, 1, NULL, 0);
#if !defined(MACPLUS) || defined(SE30)
	/* (not answered in time -- an app busy a while, FrogSurf laying out a
	 * page again: its pointer's part taken off late, what was under it
	 * then put back over what we'd drawn since -- half a pointer left on
	 * the window beside: the lease's place drawn again at its answer) */
	if (c->reading)
		c->late = lease_or(c->late, a->lease);
#endif
	if (c->reading)			/* (it's being read: its answer comes later) */
		return;
	until = now_ms() + LEASE_WAIT;
	while (c->acks == acks && c->in >= 0) {
		long long d = until - now_ms();
		struct timeval tv;
		fd_set rd;

		if (d <= 0)
			break;
		tv.tv_sec = 0;
		tv.tv_usec = d * 1000;
		FD_ZERO(&rd);
		FD_SET(c->in, &rd);
		if (select(c->in + 1, &rd, NULL, NULL, &tv) <= 0)
			break;
		app_read(c);		/* (its messages, drawn as usual, to its answer) */
	}
#if !defined(MACPLUS) || defined(SE30)
	if (c->acks == acks && c->in >= 0)
		c->late = lease_or(c->late, a->lease);
#endif
	ptr_hide_r0(R(0, 0, SW, SH));	/* (drawn again, whole: ours now) */
#ifdef MACPLUS
	if (kc)				/* (taken off as drawn, its part there left out:
					 * now the kernel's pointer may go there again) */
		kc->lx0 = kc->lx1 = 0;
#endif
}

#ifdef SND_PANEL
/* (the front buttons' box gone: each app's window under it drawn there again,
 * by the app) */
static void osd_apps_again(struct rect r)
{
	int i;

	for (i = 0; i < nwins; i++) {
		struct win *w = wins[i];
		struct rect c = r_and(w_content(w), r);

		if (w->ops != &aw_ops || r_empty(c))
			continue;
		if (((struct awin *)w->data)->pic)	/* (its picture kept: from that) */
			repaint(c);
		else
			aw_expose(w->data, R(c.x0 - w->x, c.y0 - w->y, c.x1 - w->x, c.y1 - w->y));
	}
}
#endif

static void scr_touch(struct rect r)
{
	int i;

	if (fb != scr_fb)
		return;
	for (i = 0; i < nwins; i++) {
		struct win *w = wins[i];

		if (w->ops == &aw_ops && w != drawing_for && ((struct awin *)w->data)->leased &&
		    !r_empty(r_and(r, ((struct awin *)w->data)->lease))) {
			AWT("%lld touch %d,%d-%d,%d\n", now_ms(), r.x0, r.y0, r.x1, r.y1);
			lease_off(w);
		}
	}
}

#if !defined(MACPLUS) || defined(SE30)
/* over a leased window that wants no pointer at all (NPF_NOPTR): its tip
 * (the rest of it, partly over one, is cut off there: ptr_lease_bits) */
static int ptr_leased(void)
{
	struct rect p = R(mx, my, mx + 1, my + 1);
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->leased &&
		    ((struct awin *)wins[i]->data)->noptr &&
		    !r_empty(r_and(p, ((struct awin *)wins[i]->data)->lease)))
			return 1;
	return 0;
}

/* a leased window in r (the pointer's place: its bytes looked at then) */
static int lease_in(struct rect r)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &aw_ops && ((struct awin *)wins[i]->data)->leased &&
		    !r_empty(r_and(r, ((struct awin *)wins[i]->data)->lease)))
			return 1;
	return 0;
}

/* the pixels of screen byte bx in row y over a leased window (whose app
 * draws the pointer there itself, or wants none) */
static u8 ptr_lease_bits(int y, int bx)
{
	u8 bits = 0;
	int i;

	for (i = 0; i < nwins; i++) {
		struct awin *a = wins[i]->data;
		int lo, hi;

		if (wins[i]->ops != &aw_ops || !a->leased ||
		    y < a->lease.y0 || y >= a->lease.y1)
			continue;
		lo = a->lease.x0 - 8 * bx;
		hi = a->lease.x1 - 8 * bx;
		if (lo >= 8 || hi <= 0)
			continue;
		bits |= (0xff >> (lo > 0 ? lo : 0)) & (0xff << (8 - (hi < 8 ? hi : 8)));
	}
	return bits;
}

#endif

/* each loop: each NPF_DIRECT window leased if it can be, and not if not */
static void leases_check(void)
{
	struct rect part[16];
	int i;

#if !defined(MACPLUS) || defined(SE30)
	for (i = 0; i < NAPPC; i++)	/* (late answers' places drawn again first, here:
					 * none in a batch, none over a lease given since) */
		if (!r_empty(appcs[i].late_rep)) {
			struct rect r = appcs[i].late_rep;

			appcs[i].late_rep = R(0, 0, 0, 0);
			repaint(r);
		}
#endif
	for (i = 0; i < nwins; i++) {
		struct win *w = wins[i];
		struct awin *a;
		struct rect c;
		int can;

		if (w->ops != &aw_ops)
			continue;
		a = w->data;
		if (!a->direct)
			continue;
		c = w_content(w);
		can = a->c && a->c->in >= 0 && !quiet() && !w->tile && i == nwins - 1 &&
		      (!full_c || a->c == full_c) &&
		      c.x0 >= 0 && c.y0 >= MBH && c.x1 <= SW && c.y1 <= SH &&
		      aw_visible(w, part, 16) == 1 && r_eq(part[0], c) &&
		      !(DOCK_SHOWN && !r_empty(r_and(c, dock_reach())));
#ifdef SHADOW	/* (the NeXT's screen a picture here: apps' own drawing on the
		 * real one, none -- their commands, drawn here, in its colors) */
		can = 0;
#endif
#if !defined(MACPLUS) || defined(SE30)
		if (a->c && (!r_empty(a->c->late) || !r_empty(a->c->late_rep)))	/* (its last answer
							 * still to come, or its place still to draw) */
			can = 0;
#endif
		if (a->leased && (!can || !r_eq(a->lease, c))) {
			AWT("%lld can %d front %d vis %d\n", now_ms(), can, i == nwins - 1, aw_visible(w, part, 16));
			lease_off(w);
		}
		if (can && !a->leased) {
			short f[7] = { 1, c.x0, c.y0, c.x1 - c.x0, c.y1 - c.y0, mx - c.x0, my - c.y0 };

			AWT("%lld lease to win %d\n", now_ms(), a->id);
			ptr_hide_r0(c);
			a->lease = c;
			a->leased = 1;
#if defined(COLOR8) && defined(MACPLUS)
			vsh_inval(c);
#endif
#ifdef MACPLUS
			if (kc && a->noptr) {	/* (else the kernel draws the pointer over it:
						 * the game steps it aside as it draws) */
				kc->lx0 = c.x0;
				kc->ly0 = c.y0;
				kc->lx1 = c.x1;
				kc->ly1 = c.y1;
			}
#endif
			app_send(a->c, NE_DIRECT, a->id, f, 7, NULL, 0);
		}
	}
}

static void app_read0(void) { app_read(&appcs[0]); }
static void app_read1(void) { app_read(&appcs[1]); }
static void app_read2(void) { app_read(&appcs[2]); }

/* path started as an app (run: a copy to delete when it ends) */
static int app_launch(const char *path, const char *run)
{
	static void (*const rd[NAPPC])(void) = { app_read0, app_read1, app_read2 };
	struct appc *c = NULL;
	int to[2], from[2], i;
	short f[8];
	u8 hello[16 + CH_COUNT];

	for (i = 0; i < NAPPC && !c; i++)
		if (!appcs[i].pid)
			c = &appcs[i];
	if (!c) {
		alert("No more apps can be open.\nQuit one first.", "OK", NULL, NULL);
		return -1;
	}
	i = c - appcs;
	c->place_id = 0;
	if (!c->buf && !(c->buf = malloc(NP_MAX)))
		return -1;
	if (pipe(to) < 0)
		return -1;
	if (pipe(from) < 0) {
		close(to[0]);
		close(to[1]);
		return -1;
	}
	fcntl(to[0], F_SETFD, FD_CLOEXEC);
	fcntl(to[1], F_SETFD, FD_CLOEXEC);
	fcntl(from[0], F_SETFD, FD_CLOEXEC);
	fcntl(from[1], F_SETFD, FD_CLOEXEC);
	c->pid = vfork();
	if (c->pid == 0) {
		int nul = open("/dev/null", O_RDWR);

		/* (out of the way of 3 and 4 first) */
		int a = fcntl(to[0], F_DUPFD, 10), b = fcntl(from[1], F_DUPFD, 10);

		dup2(a, NP_FROM);		/* (dup2: open across the exec) */
		dup2(b, NP_TO);
		close(a);
		close(b);
		if (nul >= 0) {
			dup2(nul, 0);
			dup2(nul, 1);
			dup2(nul, 2);
		}
		/* (a little behind the desktop: a game busy every frame still
		 * leaves it the pointer and the menus at once) */
		setpriority(PRIO_PROCESS, 0, 4);
		execl(path, path, app_arg, (char *)0);
		_exit(127);
	}
	app_arg = NULL;
	close(to[0]);
	close(from[1]);
	if (c->pid < 0) {
		close(to[1]);
		close(from[0]);
		c->pid = 0;
		return -1;
	}
	c->out = to[1];
	c->in = from[0];
	c->n = 0;
#if !defined(MACPLUS) || defined(SE30)
	c->late = c->late_rep = R(0, 0, 0, 0);
#endif
	c->opened = 0;
	c->forced = 0;
	c->reaped = 0;
	{
		const char *b = strrchr(path, '/');

		b = b ? b + 1 : path;
		if (!strncmp(b, ".run", 4) && strchr(b, '-'))
			b = strchr(b, '-') + 1;	/* (a ProFile app's copy: /tmp/.runN-Name) */
		strncpy(c->name, b, sizeof(c->name) - 1);
	}
	c->run[0] = 0;
	if (run)
		strncpy(c->run, run, sizeof(c->run) - 1);
	c->exe[0] = 0;
	strncpy(c->exe, path, sizeof(c->exe) - 1);
#ifdef APPDISK
	c->pfloc[0] = c->pfarg[0] = 0;
	c->retried = 0;
	last_app = c;
#endif
	fcntl(c->out, F_SETFD, FD_CLOEXEC);
	fcntl(c->in, F_SETFD, FD_CLOEXEC);
	fcntl(c->out, F_SETFL, O_NONBLOCK);
	fcntl(c->in, F_SETFL, O_NONBLOCK);
	fd_watch(c->in, rd[i]);
	f[0] = SW;
	f[1] = SH;
	f[2] = font_h;
	f[3] = font_asc;
	f[4] = FW;
	f[5] = FH;
	f[6] = CH_FIRST;
	f[7] = CH_COUNT;
	memcpy(hello, sf_w, CH_COUNT);
	memcpy(hello + CH_COUNT, desk_pat, 8);	/* (and the desktop's pattern) */
	app_send(c, NE_HELLO, 0, f, 8, hello, CH_COUNT + 8);
	return 0;
}

/*
 * Force Quit (the triangle menu's): a window listing what's running that can
 * be stopped -- the apps (one busy, its window not answering, its close box
 * unheard: Dillo, a handshake's arithmetic, seconds at a time; one that never
 * opened a window), and the programs running in the terminals (htop, vim, a
 * shell's command stuck: what's in front in its pty, not the shell itself).
 * One picked, Force Quit: killed. An app's windows go as when any app ends
 * (its pipe closed); a terminal's program stopped leaves its shell, or the
 * window's closed with it (a launcher's: the program was all it ran). The
 * list kept up to date while it's open: what ends goes from it.
 */
#define FQ_MAX	12
#define FQ_LX	16
#define FQ_LY	30
#define FQ_LH	(font_h + 2)
#define FQ_ROWS	7

struct fq_ent {
	pid_t pid;			/* an app's; a terminal's: its foreground group */
	int term;			/* (a terminal's program: its group killed) */
	char name[48];
};

struct fqw {
	struct fq_ent e[FQ_MAX];
	int n, sel, held;
	long long at;			/* (the list read again: when) */
};

static struct win *fq_win;

/* what's in front in a terminal's pty: its name, or 0 (the shell, waiting) */
static pid_t term_front(struct term *t, char *name, int size)
{
	char p[32], b[32];
	pid_t pg = tcgetpgrp(t->fd);
	int fd, n;

	if (pg <= 0)
		return 0;
	*put_num(put_str(p, "/proc/"), pg, 0) = 0;
	ADD(p, "/comm");
	if ((fd = open(p, O_RDONLY)) < 0)
		return 0;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	b[n] = 0;
	if (b[n - 1] == '\n')
		b[n - 1] = 0;
	if (!strcmp(b, "sh") || !strcmp(b, "ash") || !strcmp(b, "bash") || !strcmp(b, "dash") ||
	    !strcmp(b, "login") || !strcmp(b, "busybox"))
		return 0;
	name[0] = 0;
	cat(name, size, b, (char *)0);
	return pg;
}

static int fq_read(struct fq_ent *e)
{
	int i, n = 0;

	memset(e, 0, FQ_MAX * sizeof(*e));	/* (compared whole: a second's read, the same,
						 * not drawn again) */
	for (i = 0; i < NAPPC && n < FQ_MAX; i++)
		if (appcs[i].pid > 0 && !appcs[i].forced) {
			e[n].pid = appcs[i].pid;
			e[n].term = 0;
			SET(e[n].name, appcs[i].name);
			n++;
		}
	for (i = 0; i < nwins && n < FQ_MAX; i++)
		if (wins[i]->ops == &term_ops) {
			char nm[24];
			pid_t pg = term_front(wins[i]->data, nm, sizeof(nm));

			if (pg > 0) {
				e[n].pid = pg;
				e[n].term = 1;
				/* (a launcher's window has its name: "htop (in htop)" not said) */
				SET(e[n].name, nm, " (in ",
				    strncasecmp(nm, wins[i]->title, strlen(nm)) ? wins[i]->title : "NugTerm", ")");
				n++;
			}
		}
	return n;
}

static int fq_by(struct win *w) { return w->h - 32; }	/* the buttons' top */

static void fq_draw(struct win *w, struct rect r)
{
	struct fqw *q = w->data;
	int i, lx = w->x + FQ_LX, ly = w->y + FQ_LY, lw = w->w - 2 * FQ_LX;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	text(lx, w->y + 10, "Pick a program that isn't answering:", BLACK);
	rect(lx, ly, lw, FQ_ROWS * FQ_LH + 2, BLACK);
	if (!q->n)
		text(lx + 6, ly + 1 + 1, "Nothing's running that can be stopped.", BLACK);
	for (i = 0; i < q->n && i < FQ_ROWS; i++) {
		int ry = ly + 1 + i * FQ_LH;

		if (i == q->sel)
			fill(lx + 1, ry, lx + lw - 1, ry + FQ_LH, BLACK);
		text(lx + 6, ry + 1, q->e[i].name, i == q->sel ? WHITE : BLACK);
	}
	text(lx, w->y + fq_by(w) - font_h - 6, "Anything not saved in it is lost.", BLACK);
	rbutton(w->x + w->w - 16 - 96, w->y + fq_by(w), 96, 20, "Force Quit", 1, q->held == 1,
		q->sel >= 0 && q->sel < q->n);
	rbutton(w->x + w->w - 16 - 96 - 14 - 76, w->y + fq_by(w), 76, 20, "Cancel", 0, q->held == 2, 1);
}

/* the list read again: drawn again only if it's changed, the one picked
 * kept picked (by its pid) */
static void fq_refresh(struct win *w)
{
	struct fqw *q = w->data;
	struct fq_ent e[FQ_MAX];
	pid_t was = q->sel >= 0 && q->sel < q->n ? q->e[q->sel].pid : 0;
	int i, n = fq_read(e), sel = -1;

	q->at = now_ms();
	for (i = 0; i < n; i++)
		if (e[i].pid == was)
			sel = i;
	if (n == q->n && sel == q->sel && !memcmp(e, q->e, n * sizeof(e[0])))
		return;
	memcpy(q->e, e, sizeof(e));
	q->n = n;
	q->sel = sel >= 0 ? sel : n ? 0 : -1;
	win_redraw(w);
}

static void fq_kill(struct win *w)
{
	struct fqw *q = w->data;
	struct fq_ent *e;
	int i;

	if (q->sel < 0 || q->sel >= q->n)
		return;
	e = &q->e[q->sel];
	if (e->term) {
		if (kill(-e->pid, SIGKILL) < 0)
			kill(e->pid, SIGKILL);
	} else {
		for (i = 0; i < NAPPC; i++)
			if (appcs[i].pid == e->pid)
				appcs[i].forced = 1;
		kill(e->pid, SIGKILL);
	}
	win_close(w);
}

static int fq_hit(struct win *w, int x, int y)
{
	if (y < fq_by(w) || y >= fq_by(w) + 20)
		return 0;
	if (x >= w->w - 16 - 96 && x < w->w - 16)
		return 1;
	if (x >= w->w - 16 - 96 - 14 - 76 && x < w->w - 16 - 96 - 14)
		return 2;
	return 0;
}

static void fq_click(struct win *w, int x, int y, int dbl)
{
	struct fqw *q = w->data;

	if (x >= FQ_LX && x < w->w - FQ_LX && y > FQ_LY && y < FQ_LY + 1 + FQ_ROWS * FQ_LH) {
		int i = (y - FQ_LY - 1) / FQ_LH;

		if (i < q->n) {
			if (i != q->sel) {
				q->sel = i;
				win_redraw(w);
			}
			if (dbl)
				fq_kill(w);
		}
		return;
	}
	if ((q->held = fq_hit(w, x, y)) == 1 && q->sel < 0)
		q->held = 0;
	if (q->held)
		win_redraw_r(w, R(0, fq_by(w) - 2, w->w, fq_by(w) + 22));
}

static void fq_up(struct win *w, int x, int y)
{
	struct fqw *q = w->data;
	int h = q->held;

	if (!h)
		return;
	q->held = 0;
	if (fq_hit(w, x - w->x, y - w->y) == h) {
		if (h == 1)
			fq_kill(w);
		else
			win_close(w);
		return;
	}
	win_redraw_r(w, R(0, fq_by(w) - 2, w->w, fq_by(w) + 22));
}

static void fq_key(struct win *w, const char *s, int n)
{
	struct fqw *q = w->data;
	int ch = (u8)s[0], step = 0;

	if (n >= 3 && s[0] == 033 && s[1] == '[' && (s[2] == 'A' || s[2] == 'B'))
		step = s[2] == 'A' ? -1 : 1;
	else if (n == 1 && (ch == 'w' || ch == 'W'))
		step = -1;
	else if (n == 1 && (ch == 's' || ch == 'S'))
		step = 1;
	else if (n == 1 && (ch == '\r' || ch == '\n'))
		fq_kill(w);
	else if (n == 1 && (ch == 033 || ch == '.'))
		win_close(w);
	if (step && q->n && q->sel + step >= 0 && q->sel + step < q->n) {
		q->sel += step;
		win_redraw(w);
	}
}

static void fq_tick(struct win *w)
{
	struct fqw *q = w->data;

	if (now_ms() - q->at >= 1000)
		fq_refresh(w);
}

static void fq_close(struct win *w)
{
	fq_win = NULL;
	plain_close(w);
}

static const struct win_ops fq_ops = { fq_draw, fq_key, fq_close, fq_click, fq_tick, NULL, fq_up };

/* (the menu's item: enabled with anything to stop) */
static int force_quit_any(void)
{
	struct fq_ent e[FQ_MAX];

	return fq_read(e) > 0;
}

static void force_quit(void)
{
	struct fqw *q;
	struct win *w;
	int i;

	if (fq_win) {			/* (open already: to the front) */
		win_raise(fq_win);
		return;
	}
	if (!(q = calloc(1, sizeof(*q))))
		return;
	q->n = fq_read(q->e);
	q->sel = q->n ? 0 : -1;
	/* (the app in front's picked first: what Force Quit was for, before) */
	for (i = nwins - 1; i >= 0; i--)
		if (wins[i]->ops == &aw_ops) {
			struct appc *c = ((struct awin *)wins[i]->data)->c;
			int k;

			for (k = 0; c && k < q->n; k++)
				if (!q->e[k].term && q->e[k].pid == c->pid)
					q->sel = k;
			break;
		}
	q->at = now_ms();
	w = new_win(320, FQ_LY + FQ_ROWS * FQ_LH + 2 + 8 + font_h + 6 + 20 + 12, "Force Quit", &fq_ops);
	if (!w) {
		free(q);
		return;
	}
	w->data = q;
	fq_win = w;
	center(w);
	win_add(w);
}

/* the apps of their own in /apps (the Apps menu's, after the built-in ones) */
#define NSDK	NSDK_MAX

#ifdef MMUMAC
/* a terminal program's launcher? -1 not; else 1 + its category (cat_names),
 * or 0: none named (the Apps menu's own) */
static int term_launcher(const char *path)
{
	char b[256];
	int fd = open(path, O_RDONLY), n, i, k = -1;
	char *c;

	if (fd < 0)
		return -1;
	if (lseek(fd, -8, SEEK_END) >= 0 && read(fd, b, 8) == 8 && !memcmp(b, NT_TRAILER, 8)) {
		k = 0;
		lseek(fd, 0, SEEK_SET);
		n = read(fd, b, sizeof(b) - 1);
		b[n > 0 ? n : 0] = 0;
		if ((c = strstr(b, "# NugTerm: ")))
			for (c += 11, i = 0; i < NCAT; i++)
				if (!strncasecmp(c, cat_names[i], strlen(cat_names[i])))
					k = 1 + i;
	}
	close(fd);
	return k;
}
#endif

#ifdef MMUMAC
/*
 * What each of /apps is -- an app, a terminal program (its category), or
 * neither -- kept in /root/.nugdesk-apps with its size and time: told by
 * each one's last 8 bytes, a big program's a few reads into it through
 * ext2's indirect blocks, ~90 ms each on the IIfx's disk, 3.7 s of its
 * desktop's start for 27 of them. Read again only where it's changed.
 */
#define SDK_CACHE	"/root/.nugdesk-apps"
struct sdk_known {
	char name[32];
	long size, mtime;
	signed char kind;		/* (-2 neither; -1 an app; else term_launcher's) */
};

static int sdk_kind(const char *p)
{
	int k;

	if (is_app_file(p))
		return -1;
	k = term_launcher(p);
	return k < 0 ? -2 : k;
}
#endif

static void sdk_scan(void)
{
	DIR *d = opendir("/apps");
	struct dirent *de;
	char p[80];
	struct stat st;
#ifdef MMUMAC
	static struct sdk_known kn[NSDK_MAX];
	static int nkn = -1;
	struct sdk_known now[NSDK_MAX];
	int nnow = 0, changed = 0, i;

	if (nkn < 0) {			/* (the last start's) */
		FILE *f = fopen(SDK_CACHE, "r");
		char line[100];

		nkn = 0;
		while (f && nkn < NSDK_MAX && fgets(line, sizeof(line), f)) {
			char *t1 = strchr(line, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL,
			     *t3 = t2 ? strchr(t2 + 1, '\t') : NULL;

			if (!t3 || t1 - line > 31)
				continue;
			memcpy(kn[nkn].name, line, t1 - line);
			kn[nkn].name[t1 - line] = 0;
			kn[nkn].size = atoi_(t1 + 1);
			kn[nkn].mtime = atoi_(t2 + 1);
			kn[nkn].kind = atoi(t3 + 1);
			nkn++;
		}
		if (f)
			fclose(f);
	}
#endif

	nsdk = 0;
	if (!d)
		return;
	while ((de = readdir(d)) && nsdk < NSDK) {
		if (de->d_name[0] == '.' || strlen(de->d_name) > 31)
			continue;
		strcpy(p, "/apps/");
		strcat(p, de->d_name);
		if (lstat(p, &st) < 0 || !S_ISREG(st.st_mode))
			continue;
#ifdef MMUMAC
		{
			int k = -3;

			for (i = 0; i < nkn; i++)
				if (!strcmp(kn[i].name, de->d_name) && kn[i].size == (long)st.st_size &&
				    kn[i].mtime == (long)st.st_mtime)
					k = kn[i].kind;
			if (k == -3) {		/* (new, or changed: looked at) */
				k = sdk_kind(p);
				changed = 1;
			}
			if (nnow < NSDK_MAX) {
				strcpy(now[nnow].name, de->d_name);
				now[nnow].size = st.st_size;
				now[nnow].mtime = st.st_mtime;
				now[nnow++].kind = k;
			}
			if (k == -2)
				continue;
			sdk_term[nsdk] = k;
		}
#else
		if (!is_app_file(p))
			continue;
#endif
		strcpy(sdk_names[nsdk++], de->d_name);
	}
	closedir(d);
#ifdef MMUMAC
	if (changed || nnow != nkn) {	/* (kept for the next start) */
		FILE *f = fopen(SDK_CACHE ".new", "w");

		for (i = 0; f && i < nnow; i++)
			fprintf(f, "%s\t%ld\t%ld\t%d\n", now[i].name, now[i].size, now[i].mtime, now[i].kind);
		if (f) {
			int ok = !fflush(f) && !fsync(fileno(f));

			if (!fclose(f) && ok)
				rename(SDK_CACHE ".new", SDK_CACHE);
		}
		memcpy(kn, now, nnow * sizeof(now[0]));
		nkn = nnow;
	}
#endif
}

static void sdk_run(int i)
{
	char p[80];

	if (i < 0 || i >= nsdk)
		return;
	strcpy(p, "/apps/");
	strcat(p, sdk_names[i]);
#ifdef MMUMAC
	if (sdk_term[i] >= 0) {		/* (a terminal program's: in NugTerm) */
		char cmd[100];

		cmd[0] = 0;
		cat(cmd, sizeof(cmd), "exec '", p, "'", (char *)0);
		new_terminal_cmd(cmd, sdk_names[i]);
		return;
	}
#endif
#ifdef APPDISK
	app_launch_wait(p);
#else
	app_launch(p, NULL);
#endif
}

/* at the end: the apps told (their pipes closed), and waited for a little */
#ifdef ROOMCHECK
/* apps open, or terminals (Free Memory quits them) */
static int apps_open(void)
{
	int i;

	for (i = 0; i < NAPPC; i++)
		if (appcs[i].pid > 0)
			return 1;
	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &term_ops)
			return 1;
	return 0;
}
#endif

static void apps_stop(void)
{
	int i;

	for (i = 0; i < NAPPC; i++)
		if (appcs[i].pid > 0) {
			kill(appcs[i].pid, SIGTERM);
			if (appcs[i].run[0])
				unlink(appcs[i].run);
		}
}

/* ---- the desktop's icons: a click, a double click ---- */

#ifdef FINDER
static void short_open(int i);
#endif

static void desk_click(int dbl)
{
	int i;

	for (i = 0; i < NDICONS; i++) {
		struct rect r = dicon_rect(i);
		int ix = dix(i) + (DIW - 32) / 2, cx = dix(i) + DIW / 2, lw;
		char l[16], l2[16];

		if (!shown(i))
			continue;
#if defined(FINDER) && !defined(MACPLUS)	/* (as draw_desk_icon) */
		wrap2(dicons[i].name, DIW - LABEL_IN, l, l2);
		lw = max(str_w(l), str_w(l2));
#else
		fit(l, dicons[i].name, DIW - LABEL_IN);
		l2[0] = 0;
		lw = str_w(l);
#endif

		/* the icon, or its label */
		if ((r_in(R(ix, r.y0, ix + 32, r.y0 + 33), mx, my)) ||
		    r_in(R(cx - lw / 2 - 2, r.y0 + 34, cx - lw / 2 + lw + 2,
			   r.y0 + 35 + font_h + (l2[0] ? font_h + 1 : 0)), mx, my))
			break;
	}
	if (i == NDICONS)
		i = -1;
#ifdef FINDER
	if (!dbl && i >= 0 && i == dsel && (i <= 2 || dicons[i].state == VS_SHORT) &&
	    my >= diy(i) + 34) {	/* (a disk's name, a shortcut's) */
		ren.pend = 1;
		ren.at = now_ms() + DBL_MS;
		ren.serial = 0;
		ren.item = -1;
		ren.desk = i;
	}
	if (dbl)
		ren.pend = 0;
#endif
	if (dbl && i >= 0 && i == dsel) {
#ifdef FINDER
		if (dicons[i].state == VS_SHORT) {
			short_open(i);
			return;
		}
		if (i == TRASH) {
			folder_open(TRASH, "", "Trash");
			return;
		}
#endif
		if (dicons[i].path)
			folder_open(i, dicons[i].path, dicons[i].name);
#ifdef MACDISK
		else if (dicons[i].state == VS_HFS) {
			char root[40];

			strcpy(root, dicons[i].name);
			strcat(root, ":");
			folder_open(i, root, dicons[i].name);
		} else if (i == 2 || i == 3)
			initialize(i);
#endif
		return;
	}
#ifdef FINDER
	if (i >= 0 && !dbl && (shift_state() & 1)) {	/* Shift: one more, or one less */
		int k;

		ren.pend = 0;
		select_only(NULL, -1, dsel);		/* (no folder's at once) */
		for (k = 0; k < nwins; k++)
			if (wins[k]->ops->draw == folder_draw) {
				struct folder *f = wins[k]->data;
				int j;

				for (j = 0; j < f->n; j++)
					if (f->items[j].picked) {
						f->items[j].picked = 0;
						folder_cell_redraw(wins[k], j);
					}
			}
		if (dsel >= 0)
			dpick |= 1u << dsel;
		dpick ^= 1u << i;
		k = dsel;
		dsel = (dpick >> i & 1) ? i : -1;
		for (k = 0; k < NDICONS && dsel < 0; k++)
			if (dpick >> k & 1)
				dsel = k;
		repaint(dicon_rect(i));
		if (dpick >> i & 1)
			drag_start(NULL, 0, i);
		return;
	}
	if (i >= 0 && ((dpick >> i & 1) || i == dsel) && dsel_count() > 1) {
		if (dsel >= 0)			/* (one of several: all dragged) */
			dpick |= 1u << dsel;
		dpick |= 1u << i;
		dsel = i;
		drag_start(NULL, 0, i);
		drag.keep = 1;
		return;
	}
	if (dpick)
		picks_clear();
#endif
	select_only(NULL, -1, i);
#ifdef FINDER
	if (i >= 0)			/* (moved about the desktop, or a shortcut trashed) */
		drag_start(NULL, 0, i);
	else if (!dbl) {		/* the space: a box, the icons it takes selected */
		drag_start(NULL, -1, -1);
		drag.box = 1;
		drag.bx = mx;
		drag.by = my;
	}
#else
	if (is_mac(i))
		drag_start(NULL, 0, i);
#endif
}

/* ---- the menus ---- */

static struct rect menu_rect(void)
{
	return R(menu_x, menu_y, menu_x + menu_w, menu_y + menu_h);
}

static int mitem_y(int i)
{
	int y = menu_y + 2, k;

	for (k = 0; k < i; k++)
		y += mitem_h(&mitems[k]);
	return y;
}

/* a menu's box, w by h at x, y: its outline, its shadow (in color its
 * face and its bevel too) */
static void menu_box(int x, int y, int w, int h)
{
#ifdef COLOR8
	fill(x, y, x + w - 2, y + h - 2, FACE);
	rect_c(x, y, w - 2, h - 2, C_BLACK);
	bevel(x + 1, y + 1, x + w - 3, y + h - 3, 0);
	fill_c(x + w - 2, y + 2, x + w, y + h, C_DARK);	/* the shadow */
	fill_c(x + 2, y + h - 2, x + w - 2, y + h, C_DARK);
	return;
#endif
	fill(x, y, x + w, y + h, WHITE);
	rect(x, y, w - 2, h - 2, BLACK);
	fill(x + w - 2, y + 2, x + w, y + h, BLACK);	/* the shadow */
	fill(x + 2, y + h - 2, x + w, y + h, BLACK);
}

static void draw_mitem(int i, int hot)
{
	struct mitem *m = &mitems[i];
	int y = mitem_y(i), x;

	if (!m->label[0]) {			/* a dotted separator */
#ifdef COLOR8				/* (in color: a groove) */
		fill_c(menu_x + 2, y + 3, menu_x + menu_w - 4, y + 4, C_SHAD);
		fill_c(menu_x + 2, y + 4, menu_x + menu_w - 4, y + 5, C_WHITE);
		return;
#endif
		for (x = 1; x < menu_w - 3; x += 2)
			fill(menu_x + x, y + 3, menu_x + x + 1, y + 4, BLACK);
		return;
	}
#ifdef COLOR8	/* (on the gray, inside its bevel; grayed: its words gray) */
	if (!m->enabled)
		hot = 0, ink = C_SHAD;
	fill(menu_x + 2, y, menu_x + menu_w - 4, y + MITEM_H, hot ? HILITE : FACE);
#else
	fill(menu_x + 1, y, menu_x + menu_w - 3, y + MITEM_H, hot ? BLACK : WHITE);
#endif
	text(menu_x + 14, y + (MITEM_H - font_h) / 2, m->label, hot ? WHITE : BLACK);
	if (m->check) {			/* a check mark */
		static const u16 tick[7] = { 0x0200, 0x0600, 0x0c00, 0x9800, 0xf000, 0x6000, 0x2000 };

		blit(menu_x + 3, y + (MITEM_H - 7) / 2, 7, 7, tick, hot ? P_CLR : P_SET);
	}
	if (m->key) {			/* the Command key's cloverleaf, the key */
		static const u16 clover[9] = {
			0x6300, 0x9480, 0x9480, 0x7F00, 0x1400, 0x7F00, 0x9480, 0x9480, 0x6300
		};
		char k[2] = { m->key, 0 };

		blit(menu_x + menu_w - 32, y + 3, 9, 9, clover, hot ? P_CLR : P_SET);
		text(menu_x + menu_w - 20, y + (MITEM_H - font_h) / 2, k, hot ? WHITE : BLACK);
	}
	if (m->action == A_SUB) {		/* a menu of its own: a triangle */
		int k;

		for (k = 0; k < 4; k++)
			fill(menu_x + menu_w - 16 + k, y + MITEM_H / 2 - 4 + k, menu_x + menu_w - 15 + k,
			     y + MITEM_H / 2 + 4 - k, hot ? WHITE : BLACK);
	}
#ifdef COLOR8
	ink = C_BLACK;
#else
	if (!m->enabled)			/* grayed: half its pixels out */
		fill(menu_x + 1, y, menu_x + menu_w - 3, y + MITEM_H, DIM);
#endif
}

/*
 * A submenu (the Apps menu's Accessories, Games ...): opened at its
 * item's right while that item's hot, its own items, what's under it
 * kept as the menu's is.
 */
#ifdef APPDISK
/* (its items: allocated while it's open -- kept, 1.2 KB, they took the
 * desktop's data past the 32 KB a process may have beside a shell) */
static struct mitem *subitems;
static int sub_n, sub_x, sub_y, sub_w, sub_h, sub_hot = -1, sub_open, sub_of = -1;
/* (a submenu opened once the pointer rests on its item, as the Mac's: run
 * down the menu, each one passed was opened and closed -- the apps' folders
 * read, its picture kept and drawn -- and the pointer fell behind) */
#define SUB_DELAY	130		/* ms */
static int sub_pend = -1;
static long long sub_at;
/* (the apps listed once while the menu's open, not again for each submenu:
 * sdk_scan reads the apps' folders) */
static struct appent *sub_apps;
static int sub_napps;
static pixb *sub_under;
static int sub_bx, sub_bw;

static struct rect sub_rect(void) { return R(sub_x, sub_y, sub_x + sub_w, sub_y + sub_h); }

static void draw_subitem(int i, int hot)
{
	int y = sub_y + 2 + i * MITEM_H;

#ifdef COLOR8
	fill(sub_x + 2, y, sub_x + sub_w - 4, y + MITEM_H, hot ? HILITE : FACE);
#else
	fill(sub_x + 1, y, sub_x + sub_w - 3, y + MITEM_H, hot ? BLACK : WHITE);
#endif
	text(sub_x + 14, y + (MITEM_H - font_h) / 2, subitems[i].label, hot ? WHITE : BLACK);
}

static void close_sub(void)
{
	struct rect b = sub_rect(), old = clip;
	int y;

	free(subitems);
	subitems = NULL;
	if (!sub_open)
		return;
	ptr_hide_r(b);
	if (sub_under) {
		for (y = b.y0; y < b.y1 && y < SH; y++)
			scr_cpy(fb + y * STRIDE + sub_bx, sub_under + (y - b.y0) * sub_bw, sub_bw * sizeof(pixb));
		free(sub_under);
		sub_under = NULL;
	} else {
		clip = R(0, 0, SW, SH);
		repaint(b);
		clip = old;
	}
	sub_open = 0;
	sub_hot = sub_of = -1;
}

static int mitem_y(int i);

static void open_sub(int item)
{
	struct rect b, old = clip;
	int i, j, w = 0, y;

	close_sub();
	sub_n = 0;
	if (!(subitems = malloc(NPF * sizeof(*subitems))))
		return;
	if (!sub_apps) {
		if (!(sub_apps = malloc((NAPPS + NSDK_MAX + NPF) * sizeof(*sub_apps))))
			return;
		sub_napps = app_list(sub_apps, NAPPS + NSDK_MAX + NPF);
	}
	{				/* its kind's apps, by name */
		struct appent *l = sub_apps;
		int n = sub_napps;

		for (i = 0; i < n && sub_n < NPF; i++)
			if (l[i].cat == mitems[item].arg) {
				struct mitem *m = &subitems[sub_n++];

				memset(m, 0, sizeof(*m));
				strncpy(m->label, l[i].name, sizeof(m->label) - 1);
				m->action = l[i].action;
				m->arg = l[i].arg;
				m->enabled = 1;
			}
	}
	for (i = 1; i < sub_n; i++)
		for (j = i; j > 0 && strcasecmp(subitems[j - 1].label, subitems[j].label) > 0; j--) {
			struct mitem t = subitems[j];

			subitems[j] = subitems[j - 1];
			subitems[j - 1] = t;
		}
	if (!sub_n)
		return;
	for (i = 0; i < sub_n; i++)
		w = max(w, str_w(subitems[i].label));
	sub_w = w + 28 + 2;
	sub_h = 2 + sub_n * MITEM_H + 4;
	sub_x = menu_x + menu_w - 4;
	sub_y = mitem_y(item) - 2;
	if (sub_x + sub_w > SW)		/* (no room at the right: at the left) */
		sub_x = menu_x - sub_w + 4;
	if (sub_y + sub_h > SH)
		sub_y = SH - sub_h;
	b = sub_rect();
	ptr_hide_r(b);
	sub_bx = b.x0 >> 3;
	sub_bw = ((b.x1 + 7) >> 3) - sub_bx;
	sub_under = malloc(sizeof(pixb) * sub_bw * (b.y1 - b.y0));
	if (sub_under)
		for (y = b.y0; y < b.y1; y++)
			scr_cpy(sub_under + (y - b.y0) * sub_bw, fb + y * STRIDE + sub_bx, sub_bw * sizeof(pixb));
	clip = R(0, 0, SW, SH);
	menu_box(sub_x, sub_y, sub_w, sub_h);
	for (i = 0; i < sub_n; i++)
		draw_subitem(i, 0);
	clip = old;
	sub_open = 1;
	sub_of = item;
	sub_hot = -1;
}

/* (the submenu the pointer rests on: opened, its time come) */
static void sub_tick(void)
{
	if (sub_pend < 0)
		return;
	if (open_menu < 0 || menu_hot != sub_pend) {
		sub_pend = -1;
		return;
	}
	if (now_ms() >= sub_at) {
		int it = sub_pend;

		sub_pend = -1;
		open_sub(it);
	}
}

static int subitem_at(int x, int y)
{
	if (!sub_open || x < sub_x + 1 || x >= sub_x + sub_w - 3 || y < sub_y + 2 ||
	    y >= sub_y + 2 + sub_n * MITEM_H)
		return -1;
	return (y - sub_y - 2) / MITEM_H;
}

static int in_sub(int x, int y)
{
	return sub_open && x >= sub_x && x < sub_x + sub_w && y >= sub_y && y < sub_y + sub_h;
}
#else
static const int sub_open = 0;
static void close_sub(void) { }
static int in_sub(int x, int y) { return 0; }
#endif

/*
 * A menu drawn off the screen and shown in one go (drawn there, its items
 * came one by one: a quarter second on the Plus), and kept: opened again
 * the same -- its items, where it is -- only put back on the screen.
 * (Only its rows' bytes are kept: a few KB a menu, on the heap.)
 */
#ifdef PROFILE		/* (the Lisa: its memory -- and none drawn ahead) */
#define MENU_PICS	4
#else
#define MENU_PICS	10
#endif
static struct menu_pic {
	unsigned sig;
	struct rect r;
	pixb *rows;			/* r's bytes only: rows of bw, from byte bx */
	int bx, bw;
} menu_pics[MENU_PICS];

static unsigned menu_sig(void)
{
	unsigned h = 2166136261u;
	int i;
	const char *p;

	h = (h ^ (unsigned)open_menu) * 16777619u;
	h = (h ^ (unsigned)(menu_owner != NULL)) * 16777619u;
	h = (h ^ (unsigned)(menu_x << 16 | menu_y)) * 16777619u;
	h = (h ^ (unsigned)(menu_w << 16 | menu_h)) * 16777619u;
	h = (h ^ (unsigned)menu_hot) * 16777619u;
	for (i = 0; i < menu_n; i++) {
		for (p = mitems[i].label; *p; p++)
			h = (h ^ (u8)*p) * 16777619u;
		h = (h ^ (unsigned)(mitems[i].enabled << 24 | mitems[i].check << 16 |
				    (u8)mitems[i].key << 8 | mitems[i].action)) * 16777619u;
	}
	return h;
}

static void draw_menu_now(void)
{
	int i;

	menu_box(menu_x, menu_y, menu_w, menu_h);
	for (i = 0; i < menu_n; i++)
		draw_mitem(i, i == menu_hot);
}

/* a menu's picture on the screen: all of its rectangle but the corners its
 * shadow leaves (what's under it shows there: not the picture's) */
static void menu_put(const struct menu_pic *mp)
{
	int x = menu_x, y = menu_y, w = menu_w, h = menu_h;
	struct rect r = mp->r;

	pic_put(mp->rows, mp->bw, mp->bx, r.y0, r_and(r, R(x, y, x + w - 2, y + 2)));
	pic_put(mp->rows, mp->bw, mp->bx, r.y0, r_and(r, R(x, y + 2, x + w, y + h - 2)));
	pic_put(mp->rows, mp->bw, mp->bx, r.y0, r_and(r, R(x + 2, y + h - 2, x + w, y + h)));
}

/* (pre: drawn ahead, kept but not shown -- menu_prerender) */
static void draw_menu_to(int pre)
{
	struct rect old = clip, r = r_and(menu_rect(), R(0, 0, SW, SH));
	struct menu_pic *mp = NULL;
	unsigned sig;
	int i, h = r.y1 - r.y0;
	pixb *buf;

	clip = R(0, 0, SW, SH);
	if (fb != scr_fb || stride != STRIDE || r_empty(r)) {
		if (!pre)
			draw_menu_now();
		clip = old;
		return;
	}
	sig = menu_sig();
	for (i = 0; i < MENU_PICS; i++)
		if (menu_pics[i].rows && menu_pics[i].sig == sig && r_eq(menu_pics[i].r, r)) {
			if (!pre)
				menu_put(&menu_pics[i]);	/* (as it was drawn before) */
			clip = old;
			return;
		}
	/* (a slot for it: this menu's own, by its title, else a free one) */
	i = open_menu >= 0 && open_menu < MENU_PICS && !menu_owner ? open_menu : MENU_PICS - 1;
	mp = &menu_pics[i];
	free(mp->rows);
	mp->rows = NULL;
	buf = malloc(h * STRIDE * sizeof(pixb));	/* (drawn as the screen's rows, kept as its bytes) */
	if (!buf) {
		if (!pre)
			draw_menu_now();
		clip = old;
		return;
	}
	fb = buf - r.y0 * STRIDE;
	draw_menu_now();
	fb = scr_fb;
	mp->bx = r.x0 >> 3;
	mp->bw = ((r.x1 + 7) >> 3) - mp->bx;
	mp->rows = malloc(h * mp->bw * sizeof(pixb));
	if (mp->rows)
		for (i = 0; i < h; i++)
			memcpy(mp->rows + i * mp->bw, buf + i * STRIDE + mp->bx, mp->bw * sizeof(pixb));
	mp->sig = sig;
	mp->r = r;
	if (!pre) {
		if (mp->rows)
			menu_put(mp);
		else
			band_put(buf, r);
	}
	free(buf);
	clip = old;
}

static void draw_menu(void)
{
	draw_menu_to(0);
}

/*
 * The menu bar's menus drawn ahead, while nothing's happening (a second of
 * it): one at a time, each kept, so a menu opened the first time is shown
 * at once too. (A menu that's changed since -- an item grayed -- is drawn
 * anew when it opens, as ever.)
 */
static void menu_layout(struct win *owner, int which);
static int menu_pre_next;		/* the bar's next title to draw ahead (bar_set: 0) */

static int menu_pre_pending(void)
{
#ifdef PROFILE		/* (the Lisa: none -- an app starting needs the memory) */
	return 0;
#else
	return menu_pre_next < NTITLES;
#endif
}

/* the menus' pictures kept, freed (an app short of memory) */
static void menu_pics_free(void)
{
	int i;

	for (i = 0; i < MENU_PICS; i++) {
		free(menu_pics[i].rows);
		menu_pics[i].rows = NULL;
	}
}

static void menu_prerender(void)
{
	int which;

	if (open_menu >= 0 || quiet() || fb != scr_fb)
		return;
	while ((which = menu_pre_next++) < NTITLES) {
		open_menu = which;	/* (menu_sig's: as when it's opened) */
		menu_hot = -1;
		menu_layout(NULL, which);
		if (menu_n)
			draw_menu_to(1);
		open_menu = -1;
		menu_owner = NULL;
		menu_n = 0;
		return;			/* (one at a time) */
	}
}

static void close_menu(void)
{
	struct rect b;
	int y;

	if (open_menu < 0)
		return;
	close_sub();			/* (its submenu first: it's over it) */
#ifdef APPDISK
	sub_pend = -1;
	free(sub_apps);
	sub_apps = NULL;
#endif
	b = menu_rect();
	ptr_hide_r(R(0, 0, SW, b.y1));
	if (menu_under) {			/* put back what was under it */
		for (y = b.y0; y < b.y1 && y < SH; y++)
			scr_cpy(fb + y * STRIDE + under_bx, menu_under + (y - b.y0) * under_bw, under_bw * sizeof(pixb));
		free(menu_under);
		menu_under = NULL;
	}
	clip = R(0, 0, SW, SH);
	if (menu_owner)
		menu_owner->ops->menus->title(menu_owner, open_menu, 0);
	else
		draw_title(open_menu, 0);
	open_menu = menu_hot = -1;
	menu_tracking = menu_sticky = 0;
	if (!under_bw)
		repaint(b);
	under_bw = 0;
	if (!r_empty(rep_pend)) {	/* (what changed while it was open) */
		b = rep_pend;
		rep_pend = R(0, 0, 0, 0);
		repaint(b);
	}
}

/* a menu's items, and its place and size (what it is, before it's drawn) */
static void menu_layout(struct win *owner, int which)
{
	int i, w = 0, keys = 0;

	menu_owner = owner;
	menu_n = 0;
	if (owner)
		owner->ops->menus->build(owner, which, &menu_x, &menu_y);
	else {
		build_menu(which);
		menu_x = mtitle_x[which];
		menu_y = MBH - 1;
	}
	for (i = 0; i < menu_n; i++) {
		w = max(w, str_w(mitems[i].label) + (mitems[i].action == A_SUB ? 16 : 0));
		keys |= mitems[i].key;
	}
	menu_w = w + 28 + 2 + (keys ? 36 : 0);
	menu_h = 2 + 2 + 2;
	for (i = 0; i < menu_n; i++)
		menu_h += mitem_h(&mitems[i]);
	if (menu_x + menu_w > SW)
		menu_x = SW - menu_w;
	if (menu_y + menu_h > SH)
		menu_y = SH - menu_h;
}

/* a menu opened: the menu bar's (owner NULL), or a window's */
static void open_menu_at(struct win *owner, int which)
{
	struct rect b;
	int y;

	close_menu();
	menu_layout(owner, which);
	open_menu = which;
	menu_hot = -1;
	b = menu_rect();
	ptr_hide_r(R(0, 0, SW, b.y1));
	/* what's under it kept (none: it's drawn again when it closes) */
	under_bx = b.x0 >> 3;
	under_bw = ((b.x1 + 7) >> 3) - under_bx;
	menu_under = malloc(sizeof(pixb) * under_bw * (b.y1 - b.y0));
	if (menu_under)
		for (y = b.y0; y < b.y1; y++)
			scr_cpy(menu_under + (y - b.y0) * under_bw, fb + y * STRIDE + under_bx, under_bw * sizeof(pixb));
	else
		under_bw = 0;
	clip = R(0, 0, SW, SH);
	if (owner)
		owner->ops->menus->title(owner, which, 1);
	else
		draw_title(which, 1);
	draw_menu();
}

static void open_menu_n(int which)
{
	open_menu_at(NULL, which);
}

/* the title under the pointer, of the open menu's owner (the bar's) */
static int mtitle_at(int x, int y);

static int open_title_at(int x, int y)
{
	if (menu_owner)
		return menu_owner->ops->menus->title_at(menu_owner, x, y);
	return mtitle_at(x, y);
}

static int mitem_at(int x, int y)
{
	int i;

	if (open_menu < 0 || x < menu_x + 1 || x >= menu_x + menu_w - 3)
		return -1;
	for (i = 0; i < menu_n; i++) {
		int iy = mitem_y(i);

		if (y >= iy && y < iy + mitem_h(&mitems[i]))
			return mitems[i].label[0] && mitems[i].enabled ? i : -1;
	}
	return -1;
}

static int mtitle_at(int x, int y)
{
	int i;

	if (y < 0 || y >= MBH)
		return -1;
	for (i = 0; i < NTITLES; i++)
		if (x >= mtitle_x[i] && x < mtitle_x[i] + mtitle_w[i])
			return i;
#ifdef CPU_MENU
	if (cpu_menu_on() && x >= CPU_X && x < CPU_X + CPU_W)
		return MT_CPU;
#endif
	return -1;
}

static void hfsd_stop(void);

static void do_restart(void)
{
	hfsd_stop();
	kill(1, SIGTERM);	/* (as reboot: init's) */
}

#ifdef ROOMCHECK
/*
 * "Boot into DOOM" (an app's NP_RESTART 1): the hard disk's second system
 * armed -- stage 2 boots it, once (floppy/stage2.c). Where its flag block
 * is: the boot blocks' payload offset (the first, at 0x8C), and there the
 * stage 2 header's (S2_ALT, its part 2 offset). 0, or -1: no DOOM here.
 */
static int doom_arm(void)
{
	unsigned char b[512];
	unsigned long off;
	int fd = open("/dev/hd0", O_RDWR), r = -1;

	if (fd < 0)
		return -1;
	if (read(fd, b, 512) != 512)
		goto out;
	off = (unsigned long)b[0x8C] << 24 | b[0x8D] << 16 | b[0x8E] << 8 | b[0x8F];
	if (off & 511 || lseek(fd, off, SEEK_SET) != (off_t)off || read(fd, b, 512) != 512 ||
	    memcmp(b, "MacPlusLinuxBoot", 16) || !(b[43] & 2))
		goto out;
	off = (unsigned long)b[28] << 24 | b[29] << 16 | b[30] << 8 | b[31];
	if (off & 511 || lseek(fd, off, SEEK_SET) != (off_t)off || read(fd, b, 512) != 512 ||
	    memcmp(b, "MacPlusLinuxDOOM", 16))
		goto out;
	b[16] = b[17] = b[18] = 0, b[19] = 1;	/* (armed) */
	if (lseek(fd, off, SEEK_SET) == (off_t)off && write(fd, b, 512) == 512)
		r = 0;
out:
	close(fd);
	return r;
}
#endif

static void do_shutdown(void)
{
	hfsd_stop();
	kill(1, SIGUSR2);	/* (as poweroff) */
}

static void do_quit(void)
{
	quit = 1;
}

#ifdef ROOMCHECK
/*
 * Free Memory: what to do as the desktop starts again (/tmp/.nugdesk-again:
 * the app to start, "r", and each folder window, "f", where it was), and
 * the desktop quit -- main then starts it again (again).
 */
static int again;

static void do_again(void)
{
	int fd = open("/tmp/.nugdesk-again", O_WRONLY | O_CREAT | O_TRUNC, 0644), i, k;
	char b[400], *q;

	if (fd >= 0) {
		b[0] = 0;
		cat(b, sizeof(b), "r\t", room_loc, "\t", room_name, "\t", room_arg, "\n", (char *)0);
		write(fd, b, strlen(b));
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops == &folder_ops && !wins[i]->tile) {
				struct folder *f = wins[i]->data;
				int v[5] = { f->vol, wins[i]->x, wins[i]->y, wins[i]->w, wins[i]->h };

				q = put_str(b, "f");
				for (k = 0; k < 5; k++) {
					*q++ = '\t';
					q = put_num(q, v[k], 0);
				}
				*q = 0;
				cat(b, sizeof(b), "\t", f->path, "\t", wins[i]->title, "\n", (char *)0);
				write(fd, b, strlen(b));
			}
		close(fd);
	}
	wait_open("Freeing memory...");
	again = 1;
	quit = 1;
}

static void room_ok(int yes)
{
	if (yes)
		close_editors(do_again);
}

/* (as it starts: what Free Memory left to do) */
static char *again_todo;
static char again_loc[170], again_name[32], again_arg[160];

static void again_load(void)
{
	char *p = slurp("/tmp/.nugdesk-again"), *e;

	unlink("/tmp/.nugdesk-again");
	if (!*p || !(again_todo = malloc(strlen(p) + 1)))
		return;
	strcpy(again_todo, p);
	if (p[0] == 'r' && (e = strchr(again_todo, '\n'))) {
		*e = 0;			/* (its fields: not the newline) */
		field(again_todo, 1, again_loc, sizeof(again_loc));
		field(again_todo, 2, again_name, sizeof(again_name));
		field(again_todo, 3, again_arg, sizeof(again_arg));
		memmove(again_todo, e + 1, strlen(e + 1) + 1);
	}
}

/* the folder windows that were open, those whose disks are here */
static void again_folders(void)
{
	char *l = again_todo, *e, v[8], path[120], title[40];
	int n[5], k, left = 0;

	if (!again_todo)
		return;
	for (; *l; l = e + 1) {
		if (!(e = strchr(l, '\n')))
			break;
		if (l[0] != 'f')
			continue;
		*e = 0;			/* (its fields: not the newline) */
		for (k = 0; k < 5; k++)
			n[k] = atoi(field(l, k + 1, v, sizeof(v)));
		if (is_mac(n[0]) && dicons[n[0]].state != VS_HFS) {
			left = 1;		/* (its disk not yet mounted) */
			*e = '\n';
			continue;
		}
		field(l, 6, path, sizeof(path));
		field(l, 7, title, sizeof(title));
		l[0] = '-';
		for (k = 0; k < 4; k++)
			next_place[k] = n[k + 1];
		folder_open(n[0], path, title);
		next_place[2] = 0;
		*e = '\n';
	}
	if (!left) {
		free(again_todo);
		again_todo = NULL;
	}
}

/* a disk's apps listed: the app Free Memory was for, started (its room
 * not offered again); or, none, the folders */
static void again_ready(int vol)
{
	if (again_name[0] && again_loc[0] == '@' && 2 + again_loc[1] - '0' == vol) {
		char loc[170], name[32], arg[160];

		strcpy(loc, again_loc);
		strcpy(name, again_name);
		strcpy(arg, again_arg);
		again_name[0] = 0;
		again_run = 1;
		pf_run(loc, name, arg[0] ? arg : NULL);
		if (!run_wait)		/* (started at once, or not at all) */
			again_after();
		return;
	}
	if (!again_name[0])
		again_folders();
}

static void again_after(void)
{
	if (!again_run)
		return;
	again_run = 0;
	again_folders();
}
#elif defined(APPDISK)
static void again_after(void) { }
#endif

/* (each NugEdit with changes asked first) */
static void restart_ok(int yes)
{
	if (yes)
		close_editors(do_restart);
}

static void shutdown_ok(int yes)
{
	if (yes)
		close_editors(do_shutdown);
}

static void do_mitem(int i)
{
	struct mitem m = mitems[i];
	struct win *owner = menu_owner;
	int t = open_menu;

	close_menu();
	if (owner) {
		owner->ops->menus->choose(owner, t, i);
		return;
	}
	switch (m.action) {
	case A_ABOUT:
		about();
		break;
#if defined(SE30) && defined(APPDISK)
	case A_SYSINFO:
		if (is_app_file(SYSINFO_APP))
			app_launch_wait(SYSINFO_APP);
		break;
#endif
	case A_SETTINGS:
		settings_open();
		break;
	case A_FORCEQUIT:
		force_quit();
		break;
#ifdef CPU_MENU
	case A_CPU:
		cpu_ask(m.arg);
		break;
#endif
	case A_RESTART:
		alert("Restart the " MACHINE "?", "Cancel", "Restart", restart_ok);
		break;
	case A_SHUTDOWN:
		alert("Shut down the " MACHINE "?", "Cancel", "Shut Down", shutdown_ok);
		break;
	case A_QUIT:
		close_editors(do_quit);
		break;
	case A_COPY:
	case A_PASTE:
		editor_edit(m.action == A_COPY);
		break;
	case A_APP:
		apps[m.arg].run();
		break;
	case A_SDK:
		sdk_run(m.arg);
		break;
#ifdef APPDISK
	case A_PFAPP:
		pf_app_open(pf_apps[m.arg]);
		break;
#endif
#ifdef FINDER
	case A_VIEW:
	case A_SORT:
		view_do(m.action, m.arg);
		break;
	case A_ARRANGE:
		desk_arrange();
		break;
#ifdef APPMENUS
	case A_APPITEM:
		app_item(t, m.arg);
		break;
	case A_APPSW:
		app_switch(m.arg);
		break;
	case A_TERMITEM:
		term_item(m.arg);
		break;
	case A_WINITEM:
		win_item(i);
		break;
#endif
	case A_EMPTY:
		empty_trash();
		break;
#endif
#ifdef MACDISK
	case A_EJECT:
		eject(m.arg);
		break;
	case A_INIT:
		initialize(m.arg);
		break;
#endif
	}
}

/* ---- the mouse ---- */

static int drag_dx, drag_dy, drag_x, drag_y;	/* the outline: where */
static int drag_ow, drag_oh;			/* (and its size) */
static int drag_free, drag_px, drag_py;		/* (a side's window: pulled away from it --
						 * past 3 pixels -- its outline its size
						 * before; where the pointer was pressed) */
static int size_w, size_h;			/* sizing: the outline's size */
static struct win *closing;			/* its close box held */
static int click_dbl;

#ifdef COLOR8
static struct rect osx_btn(struct win *w, int i);
#endif

static struct rect closebox(struct win *w)
{
	struct rect o = w_outer(w);

	if (COPE)		/* (its knob: cope8's) */
		return R(o.x0 + 1, o.y0 + 2, o.x0 + 17, o.y0 + 18);
#ifdef COLOR8
	if (OSX)		/* (the red button: osx8's) */
		return osx_btn(w, 0);
#endif
	return R(o.x0 + 7, o.y0 + 3, o.x0 + 7 + 13, o.y0 + 3 + 13);
}

static void invert_closebox(struct win *w)
{
	struct rect o = w_outer(w), old = clip;

	ptr_hide_r(o);
	clip = R(0, 0, SW, SH);
#ifdef COLOR8	/* (in color: pressed in while it's held -- closing set as it's
		 * pressed, cleared before it's let go -- raised again after) */
	if (TB_LAYER) {		/* (see-through round it: drawn again, the layers) */
		clip = old;
		repaint(closebox(w));
		return;
	}
	close_box8(o.x0 + 8, o.y0 + 5, closing == w);
#else
	fill(o.x0 + 8, o.y0 + 6, o.x0 + 8 + 9, o.y0 + 6 + 9, INVERT);
#endif
	clip = old;
}

static struct rect grow_box(struct win *w)
{
	struct rect o = w_outer(w);

	return R(o.x1 - 1 - CXGROW, o.y1 - 1 - CYGROW, o.x1 - 1, o.y1 - 1);
}


/* a second click soon after one, at the same place, on the same thing */
static int double_click(void *on, int ms)
{
	static long long at;
	static int x, y;
	static void *in;
	long long t = now_ms();
	int dbl = t - at < ms && in == on && mx - x < 5 && x - mx < 5 && my - y < 5 && y - my < 5;

	at = dbl ? 0 : t;
	x = mx;
	y = my;
	in = on;
	return dbl;
}

#ifdef FINDER
static void ren_end(int keep);
static int ren_hit(int x, int y);
static void ren_down(int x, int y);
static void ren_moved(int x);
#endif

static void mouse_down(void)
{
	struct win *m = modal();
	int i, t;

#ifdef FINDER
	ren.pend = 0;
	if (ren.on) {
		if (ren_hit(mx, my)) {		/* (in its box: a selection) */
			ren_down(mx, my);
			return;
		}
		ren_end(1);			/* (elsewhere: the name taken) */
	}
#endif

#ifdef SND_PANEL
	if (vol_open) {			/* in the slider: set; elsewhere: it goes */
		if (r_in(vol_rect(), mx, my)) {
			vol_down = vol_drag = 1;
			vol_at(my);
		} else
			vol_hide();
		return;
	}
	if (!m && my < MBH && mx >= VOL_X - 3 && mx < VOL_X + 19) {
		vol_show();
		return;
	}
#endif
#ifdef EDITOR
	if (!m && my < MBH && mx >= TRAY_X - 2 && mx < TRAY_X + TRAY_W + 2) {
		network();
		return;
	}
#endif
#ifdef FINDER
	/* the clock: a double click, Settings (its date and time) */
	if (!m && my < MBH && mx >= SW - 16 - str_w(clock_text)) {
		if (double_click((void *)clock_text, DBL_MS) && has_settings())
			settings_open();
		return;
	}
#endif
	t = mtitle_at(mx, my);
	if (!m && t >= 0) {
		if (open_menu == t && menu_sticky)
			close_menu();
		else
			open_menu_n(t);
		menu_tracking = 1;
		return;
	}
	if (open_menu >= 0) {
		if (r_in(menu_rect(), mx, my) || in_sub(mx, my))
			menu_tracking = 1;
		else if (menu_owner && open_title_at(mx, my) == open_menu && menu_sticky)
			close_menu();
		else
			close_menu();		/* a click elsewhere: only that */
		return;
	}
#ifdef APPMENUS
	if (!m && over_bar()) {		/* the bar (or a frame beside it): dragged */
		bar_drag = 1;
		bar_dx = mx - bar_shown;
		bar_nx = bar_shown;
		outline(bar_nx - BAR_GAP, MBH, BAR_GAP + 1, SH - MBH);
		return;
	}
#endif
#ifdef COLOR8
	if (!m && dock_press())		/* (the Dock: over the windows) */
		return;
#endif
	for (i = nwins - 1; i >= 0; i--) {
		struct win *w = wins[i];
		struct rect o = w_outer(w);

		if (w->tile || !r_in(o, mx, my))
			continue;
		if (m && w != m)
			return;			/* an alert waits */
		win_raise(w);
#ifdef FINDER
		desk_focus = 0;
#endif
		if (w->flags & WF_PLAIN)
			return;
		if ((w->flags & WF_OWNGROW) &&
		    r_in(R(w->x + w->w - CXGROW, w->y + w->h - CYGROW, w->x + w->w, w->y + w->h), mx, my)) {
			sizing = w;		/* (its own box: as the grow box) */
			drag_x = o.x0;
			drag_y = o.y0;
			size_w = o.x1 - o.x0;
			size_h = o.y1 - o.y0;
			drag_dx = mx;
			drag_dy = my;
			outline(drag_x, drag_y, size_w, size_h);
			return;
		}
		if (r_in(w_content(w), mx, my)) {
			click_dbl = double_click(w, DBL_MS + 100);
			if (w->ops->click)
				w->ops->click(w, mx - w->x, my - w->y, click_dbl);
			return;
		}
		if (r_in(closebox(w), mx, my)) {
			closing = w;
			invert_closebox(w);
			return;
		}
#ifdef COLOR8
		if (OSX && r_in(osx_btn(w, 1), mx, my)) {	/* (OS-EX's yellow, green) */
			minimize(w);
			return;
		}
		if (OSX && r_in(osx_btn(w, 2), mx, my)) {
			maximize(w);
			return;
		}
#endif
		if ((w->flags & WF_GROW) && r_in(grow_box(w), mx, my)) {
			sizing = w;
			drag_x = o.x0;
			drag_y = o.y0;
			size_w = o.x1 - o.x0;
			size_h = o.y1 - o.y0;
			drag_dx = mx;
			drag_dy = my;
			outline(drag_x, drag_y, size_w, size_h);
			return;
		}
		if (my < w->y) {			/* the caption */
			if (double_click(&w->title, DBL_MS)) {
				minimize(w);
				return;
			}
			if (w->flags & WF_NOMOVE)
				return;
			dragging = w;
			drag_dx = mx - o.x0;
			drag_dy = my - o.y0;
			drag_x = o.x0;
			drag_y = o.y0;
			drag_ow = o.x1 - o.x0;
			drag_oh = o.y1 - o.y0;
			drag_free = 0;
			drag_px = mx, drag_py = my;
#ifdef COLOR8
			/* (live: the window itself moves -- not one at a side, which
			 * takes its old size back as it's pulled off: its outline) */
			drag_live = live_drag && !w->side;
			drag_seen = o;
			if (drag_live)
				return;
#endif
			outline(drag_x, drag_y, drag_ow, drag_oh);
		}
		return;
	}
	if (m)
		return;
	for (i = 0; i < nwins; i++)		/* a tile: held, inverted */
		if (wins[i]->tile && r_in(tile_rect(wins[i]->tile - 1), mx, my)) {
			tile_held = wins[i]->tile;
			tile_px = mx, tile_py = my, tile_drag = 0;
			repaint(tile_rect(tile_held - 1));
			return;
		}
#ifdef FINDER
	desk_focus = 1;
	desk_focus_w = front();
#endif
	desk_click(double_click(NULL, DBL_MS + 200));
}

static void mouse_moved(void)
{
#ifdef COLOR8
	if (dkp >= 0) {			/* (an item of the Dock held) */
		dock_moved();
		return;
	}
#endif
#ifdef FINDER
	if (ren.on && ren.drag) {
		ren_moved(mx);
		return;
	}
#endif
#ifdef SND_PANEL
	if (vol_open) {
		if (vol_down && (vol_drag || r_in(vol_rect(), mx, my))) {
			vol_drag = 1;
			vol_at(my);
		}
		return;
	}
#endif
	if (open_menu >= 0) {
		int t = open_title_at(mx, my), it;

		if (t >= 0 && t != open_menu && menu_tracking) {
			open_menu_at(menu_owner, t);
			menu_tracking = 1;
			return;
		}
		if (!menu_tracking && !menu_sticky)
			return;
#ifdef APPDISK
		if (in_sub(mx, my)) {		/* in the submenu: its item lit */
			struct rect old = clip;

			it = subitem_at(mx, my);
			if (it != sub_hot) {
				ptr_hide_r(sub_rect());
				clip = R(0, 0, SW, SH);
				if (sub_hot >= 0)
					draw_subitem(sub_hot, 0);
				sub_hot = it;
				if (it >= 0)
					draw_subitem(it, 1);
				clip = old;
			}
			return;
		}
#endif
		it = mitem_at(mx, my);
		if (it < 0 && sub_open)
			return;			/* (on the way to the submenu: it stays) */
		if (it != menu_hot) {
			struct rect old = clip;

			if (sub_open)
				close_sub();
			ptr_hide_r(menu_rect());
			clip = R(0, 0, SW, SH);
			if (menu_hot >= 0)
				draw_mitem(menu_hot, 0);
			menu_hot = it;
			if (it >= 0)
				draw_mitem(it, 1);
			clip = old;
#ifdef APPDISK
			sub_pend = -1;
			if (it >= 0 && !menu_owner && mitems[it].action == A_SUB) {
				sub_pend = it;		/* (opened when it's rested on: sub_tick) */
				sub_at = now_ms() + SUB_DELAY;
			}
#endif
		}
	} else if (dragging) {
		struct win *d = dragging;
		int x, y;

		if (d->side && !drag_free && (abs(mx - drag_px) > 3 || abs(my - drag_py) > 3)) {
			/* (pulled away from its side: its outline as it was
			 * before, the pointer as far across it) */
			int ow = drag_ow - d->w + d->zw, oh = drag_oh - d->h + d->zh;

			outline(drag_x, drag_y, drag_ow, drag_oh);
			drag_dx = (long)drag_dx * ow / drag_ow;
			drag_dy = min(drag_dy, oh - 1);
			drag_ow = ow, drag_oh = oh;
			drag_free = 1;
			drag_x = mx - drag_dx, drag_y = max(MBH, my - drag_dy);
			outline(drag_x, drag_y, drag_ow, drag_oh);
		}
		x = mx - drag_dx, y = max(MBH, my - drag_dy);
#ifdef COLOR8
		if (drag_live) {	/* (the window there now, to the pixel: a byte a
					 * pixel, no byte to line up with) */
			int nx = x + 1 + FR_L;

			drag_x = x, drag_y = y;
			if (nx != d->x || y + TOP != d->y) {
				struct rect o;

				move_window(d, nx, y + TOP);
				o = w_outer(d);
				drag_seen = R(min(drag_seen.x0, o.x0), min(drag_seen.y0, o.y0),
					      max(drag_seen.x1, o.x1), max(drag_seen.y1, o.y1));
			}
		} else
#endif
		if (x != drag_x || y != drag_y) {
			outline(drag_x, drag_y, drag_ow, drag_oh);
			drag_x = x;
			drag_y = y;
			outline(drag_x, drag_y, drag_ow, drag_oh);
		}
#ifdef APPMENUS
	} else if (bar_drag) {
		int x = bar_at(mx - bar_dx);

		if (x != bar_nx) {
			outline(bar_nx - BAR_GAP, MBH, BAR_GAP + 1, SH - MBH);
			bar_nx = x;
			outline(bar_nx - BAR_GAP, MBH, BAR_GAP + 1, SH - MBH);
		}
#endif
	} else if (drag.active) {
		drag_moved();
	} else if (sizing) {
		struct rect o = w_outer(sizing);
		int w = max(mx - o.x0, 1), h = max(my - o.y0, 1);

		if (w != size_w || h != size_h) {
			outline(drag_x, drag_y, size_w, size_h);
			size_w = w;
			size_h = h;
			outline(drag_x, drag_y, size_w, size_h);
		}
	}
#ifdef FINDER
	else if (tile_held)
		tile_moved();
#endif
}

static void mouse_up(void)
{
	int i;

#ifdef COLOR8
	if (dkp >= 0) {
		dock_released();
		return;
	}
#endif
#ifdef FINDER
	ren.drag = 0;
#endif
#ifdef SND_PANEL
	if (vol_open) {
		vol_down = 0;
		if (vol_drag) {
			vol_drag = 0;
			vol_tick();
			prefs_save();
			if (!vol_sticky)
				vol_hide();
		} else if (!vol_sticky && my < MBH && mx >= VOL_X - 3 && mx < VOL_X + 19)
			vol_sticky = 1;		/* clicked: stays for a click */
		else if (!vol_sticky)
			vol_hide();
		return;
	}
#endif

	if (open_menu >= 0) {
		int it = mitem_at(mx, my);

		menu_tracking = 0;
#ifdef APPDISK
		if (in_sub(mx, my)) {		/* an app chosen (or not) */
			int s = subitem_at(mx, my);
			struct mitem m;

			if (s >= 0)
				m = subitems[s];
			close_menu();
			if (s >= 0)
				switch (m.action) {
				case A_APP:
					apps[m.arg].run();
					break;
				case A_SDK:
					sdk_run(m.arg);
					break;
				case A_PFAPP:
					pf_app_open(pf_apps[m.arg]);
					break;
				}
			return;
		}
		if (it >= 0 && mitems[it].action == A_SUB) {
			menu_sticky = 1;	/* (let go on a submenu's item: open, for a click) */
			return;
		}
#endif
		if (it >= 0)
			do_mitem(it);
		else if (open_title_at(mx, my) == open_menu && !menu_sticky)
			menu_sticky = 1;	/* clicked: stays open for a click */
		else
			close_menu();
#ifdef APPMENUS
	} else if (bar_drag) {
		outline(bar_nx - BAR_GAP, MBH, BAR_GAP + 1, SH - MBH);
		bar_drag = 0;
		split_to(bar_nx);
		ptr_pick();		/* (not over the bar now, maybe: the arrow) */
#endif
	} else if (dragging) {
		struct win *w = dragging;
		struct rect was = w_outer(w);

		if (!drag_live)
			outline(drag_x, drag_y, drag_ow, drag_oh);
		dragging = NULL;
		/* (let go at the screen's left or right edge: that half, if it
		 * can be resized) */
#ifdef APPMENUS			/* (maximizing's, the menus': not the single disk's) */
		if ((mx <= 2 || mx >= SW - 3) && !w->tile && (w->flags & (WF_GROW | WF_OWNGROW))) {
			tile_half(w, mx <= 2 ? 1 : 2);
			return;
		}
#endif
#ifdef COLOR8
		if (drag_live) {	/* (there already; what it put off meanwhile drawn now) */
			drag_live = 0;
			repaint(r_and(drag_seen, R(0, 0, SW, SH)));
			return;
		}
#endif
		/* its content's left on a byte */
		drag_x = ((drag_x + 1 + FR_L + 4) & ~7) - 1 - FR_L;
#ifdef APPMENUS
		if (w->side) {		/* (at a side: pulled away, as it was before
					 * it went there, where it's let go) */
			if (!drag_free)
				return;
			w->side = w->zoomed = 0;
			w->w = w->zw, w->h = w->zh;
			w->x = drag_x + 1 + FR_L, w->y = drag_y + TOP;
			if (w->ops->resized)
				w->ops->resized(w);
			repaint(w_outer(w));
			repaint_minus(was, w_outer(w));
			split_check();
			return;
		}
#endif
		if (drag_x != was.x0 || drag_y != was.y0)
			move_window(w, drag_x + 1 + FR_L, drag_y + TOP);
	} else if (sizing) {
		struct win *w = sizing;
		struct rect was = w_outer(w);
		int nw = w->w + (mx - drag_dx), nh = w->h + (my - drag_dy);

		outline(drag_x, drag_y, size_w, size_h);
		sizing = NULL;
		nw = max(nw, w->minw);
		nh = max(nh, w->minh);
		if (nw != w->w || nh != w->h) {
			w->zoomed = 0;		/* (sized by hand: not maximized now) */
			w->side = 0;
			w->w = nw;
			w->h = nh;
			if (w->ops->resized)
				w->ops->resized(w);
			/* (the window once, then only what it uncovered) */
			repaint(w_outer(w));
			repaint_minus(was, w_outer(w));
		} else
			repaint(was);
	} else if (closing) {
		struct win *w = closing;

		closing = NULL;
		invert_closebox(w);
		if (r_in(closebox(w), mx, my)) {
			if (w->ops == &alert_ops)
				alert_finish(w, ((struct alert *)w->data)->b1 ? 1 : 0);
			else
				try_close(w);
		}
	} else if (drag.active) {
		drag_up();
#ifdef FINDER
	} else if (tile_held && tile_drag) {
		tile_drop();
#endif
	} else if (tile_held) {
		for (i = 0; i < nwins && wins[i]->tile != tile_held; i++)
			;
		tile_held = 0;
		if (i < nwins) {
			struct rect t = tile_rect(wins[i]->tile - 1);

			if (r_in(t, mx, my))
				restore_tile(wins[i]);
			else
				repaint(t);
		}
	} else if (front() && front()->ops->up && r_in(w_outer(front()), mx, my))
		front()->ops->up(front(), mx, my);
	else if (front() && front()->ops->up)
		front()->ops->up(front(), -1, -1);
}

static void pointer_to(int x, int y, int b)
{
	if (x != mx || y != my) {
		ptr_set(x, y);
		mouse_moved();
#ifdef COLOR8
		if (!button && open_menu < 0 && !dragging && !sizing)	/* (the Dock: magnified) */
			dock_pointer();
#endif
		ptr_pick();
	}
	if (b && !button) {
		button = b;
		mouse_down();
	} else if (!b && button) {
		button = b;
		mouse_up();
	}
}

/* ---- the test script ---- */

#define SCRIPT_MAX	2048
static char *script_buf, *script;	/* the next line, NULL: none */
static long long script_at;	/* ms: when its next line is due */
/* "sweep X0 X1 Y MS": the pointer back and forth along Y for MS, 4 pixels
 * each 16 ms, as a mouse moved by hand (a "move" jumps: a game's sees
 * none of a real mouse's stream) */
static int sw_x0, sw_x1, sw_y, sw_x, sw_dir;
static long long sw_end;

static int num(char **p)
{
	int n = 0;

	while (**p == ' ')
		(*p)++;
	while (**p >= '0' && **p <= '9')
		n = n * 10 + *(*p)++ - '0';
	return n;
}

static void script_load(const char *file)
{
	int fd = open(file, O_RDONLY), n;

	if (fd < 0 || (!script_buf && !(script_buf = malloc(SCRIPT_MAX)))) {
		if (fd >= 0)
			close(fd);
		return;
	}
	n = read(fd, script_buf, SCRIPT_MAX - 1);
	close(fd);
	if (n > 0) {
		script_buf[n] = 0;
		script = script_buf;
		if (!strncmp(script, "cascade\n", 8)) {
			cascade_windows = 1;
			script += 8;
		}
	}
}

static void keys_to_front(const char *s, int n);
#ifdef FINDER
static void ren_keys(const char *s, int n);
static void ren_tick(void);
#endif

static void script_step(void)
{
	char out[128], *line, *p;
	int n = 0, x;

	if (sw_end) {			/* (a sweep on: its next step, when due) */
		long long t = now_ms();

		if (t < script_at)
			return;
		if (t >= sw_end) {
			sw_end = 0;
		} else {
			sw_x += 4 * sw_dir;
			if (sw_x >= sw_x1 || sw_x <= sw_x0)
				sw_dir = -sw_dir;
			pointer_to(sw_x, sw_y, button);
			script_at = t + 16;
			return;
		}
	}
	if (script && !*script)
		script = NULL;
	while (script && *script && now_ms() >= script_at) {
		line = script;
		script += strcspn(script, "\n");
		if (*script)
			*script++ = 0;
		p = line + 5;
		if (!strncmp(line, "move ", 5)) {
			x = num(&p);
			pointer_to(x, num(&p), button);
		} else if (!strcmp(line, "down"))
			pointer_to(mx, my, 1);
		else if (!strcmp(line, "up"))
			pointer_to(mx, my, 0);
		else if (!strcmp(line, "dbl")) {
			pointer_to(mx, my, 1);
			pointer_to(mx, my, 0);
			pointer_to(mx, my, 1);
			pointer_to(mx, my, 0);
		} else if (!strncmp(line, "wait ", 5))
			script_at = now_ms() + num(&p);
#ifdef MMUMAC
		else if (!strncmp(line, "open ", 5)) {	/* (an app: "open ClassiCube"; "open Network") */
			char a[96] = "/apps/";

			if (!strcmp(line + 5, "Network"))
				network();
			else if (!strcmp(line + 5, "NugTerm"))
				new_terminal();
			else if (!strcmp(line + 5, "Translucent"))	/* (NugTerm's: on and off) */
				term_item(TI_GLASS);
			else {
				int k;

				for (k = 0; k < (int)(sizeof(apps) / sizeof(apps[0])) &&
				     strcmp(apps[k].name, line + 5); k++)
					;
				if (k < (int)(sizeof(apps) / sizeof(apps[0])))	/* (a built-in: "open Eyes") */
					apps[k].run();
				else {
					ADD(a, line + 5);
					app_launch(a, NULL);
				}
			}
		}
#endif
#ifdef AMIGA
		else if (!strcmp(line, "open NugTerm"))
			new_terminal();
		else if (!strncmp(line, "open ", 5)) {	/* (one in the root, or the disk's) */
			const struct app *a = builtin(line + 5);

			if (a)
				a->run();
			else
				pf_app_open(line + 5);
		} else if (!strcmp(line, "about"))
			about();
		else if (!strcmp(line, "close") && nwins)
			win_close(wins[nwins - 1]);
#endif
#ifdef SND_PANEL
		else if (!strncmp(line, "osd ", 4)) {	/* (a front button: "osd v+5" -- up 6 s,
							 * for a screenshot) */
			btn_line(line + 4);
			if (osd_until)
				osd_until = now_ms() + 6000;
		}
#endif
		else if (!strncmp(line, "sweep ", 6)) {
			p = line + 6;
			sw_x0 = num(&p);
			sw_x1 = num(&p);
			sw_y = num(&p);
			sw_end = now_ms() + num(&p);
			sw_x = sw_x0;
			sw_dir = 1;
			script_at = now_ms();
			break;
		}
		else if (!strncmp(line, "key ", 4)) {
			for (p = line + 4, n = 0; *p && n < (int)sizeof(out); p++) {
				if (*p == '\\' && p[1]) {
					p++;
					if (*p == 'c' && p[1])	/* \cX: Control-X (Command-X) */
						out[n++] = *++p & 0x1f;
					else
						out[n++] = *p == 'n' ? '\n' : *p == 'r' ? '\r' : *p == 't' ? '\t' :
						   *p == 'e' ? 033 : *p;
				} else
					out[n++] = *p;
			}
			keys_to_front(out, n);
		}
	}
}

/* ---- the clock in the menu bar: 12-hour, as the Mac's ---- */

static void clock_tick(void)
{
	static long long at = -1000;
	unsigned int m, h;
	char s[12], *p;

	if (loop_ms - at < 1000 && loop_ms >= at)	/* (once a second) */
		return;
	at = loop_ms;
	m = (unsigned long)time(NULL) % 86400 / 60, h = m / 60 % 12;	/* (time_t 64-bit: its % in 32) */

	p = put_num(s, h ? h : 12, 0);
	*p++ = ':';
	*p++ = '0' + m % 60 / 10;
	*p++ = '0' + m % 10;
	put_str(p, m / 60 < 12 ? " AM" : " PM");
	if (strcmp(s, clock_text)) {
		strcpy(clock_text, s);
		repaint(R(SW - 90, 0, SW, MBH - 1));
	}
}

/* ---- going down (init's TERM: a restart or shutdown) ---- */

static volatile sig_atomic_t going_down;

static void on_term(int sig)
{
	going_down = 1;
}

static void shutdown_notice(void)
{
	char *what = slurp("/tmp/.shutdown");

	wait_box(!strncmp(what, "reboot", 6) ? "Restarting..." :
		 !strncmp(what, "halt", 4) ? "Stopping..." : "Shutting down...");
	for (;;)
		pause();
}

static struct termios saved;
static int vt = -1;		/* the console in front (graphics mode while we run) */

static void restore(void)
{
#ifdef MACPLUS
	if (kc) {
		mpc_busy(kc);
		mpc_erase(kc);
		kc->on = 0;
	}
#endif
	ioctl(vt, KDSETMODE, KD_TEXT);
	tcsetattr(0, TCSANOW, &saved);
	write(1, "\033[H\033[J", 6);
}

#ifdef APPMENUS
static int app_key(int ch);
#endif

static void keys_to_front(const char *s, int n)
{
	struct win *f = front();
#ifdef SE30
	char cmd_k;
#endif

	if (open_menu >= 0)
		return;
#ifdef SE30
	/*
	 * The ADB keyboard has Command and Control both (the Plus's had no
	 * Control: its Command was the shell's): Command the kernel's Alt --
	 * the console's Escape before the key -- and Control its own control
	 * codes. Command-letter here as the Plus's Command (its control code,
	 * the shortcuts); in a terminal, its menu's keys, nothing to the
	 * shell. Control-letter to the front window as it is: no shortcut
	 * (Control-C the shell's).
	 */
	if (n == 2 && s[0] == 033 && s[1] > ' ' && s[1] < 127 && s[1] != '[' && s[1] != 'O') {
		int up = s[1] >= 'a' && s[1] <= 'z' ? s[1] - 32 : s[1];

		if (f && f->ops == &term_ops && !modal()) {
			switch (up) {
			case 'N': term_item(TI_NEW); break;
			case 'W': term_item(TI_CLOSE); break;
			case 'C': term_item(TI_COPY); break;
			case 'V': term_item(TI_PASTE); break;
			case 'A': term_item(TI_ALL); break;
			}
			return;
		}
		if (up < 'A' || up > 'Z')
			return;
		cmd_k = up - '@';
		s = &cmd_k;
		n = 1;
	} else if (n == 1 && s[0] >= 1 && s[0] <= 26 && s[0] != 8 && s[0] != 9 &&
		   s[0] != 10 && s[0] != 13) {
		if (f && f->ops->key && !modal())
			f->ops->key(f, s, n);
		return;
	}
#endif
#ifdef APPMENUS
	if (n == 1 && app_key((u8)s[0]))	/* (a Command-key of the front app's menus) */
		return;
#endif
#ifdef FINDER
	if (ren.on) {
		ren_keys(s, n);
		return;
	}
#endif
	/* Option-N, -W, -Q (the console's Escape and the key) */
	if (!modal() && n == 2 && s[0] == 033 && (s[1] == 'n' || s[1] == 'N'))
		new_terminal();
	else if (n == 2 && s[0] == 033 && (s[1] == 'w' || s[1] == 'W')) {
		if (f && !(f->flags & WF_MODAL))
			try_close(f);
	} else if (!modal() && n == 2 && s[0] == 033 && (s[1] == 'q' || s[1] == 'Q'))
		quit = 1;
#ifdef MACDISK
	else if (!modal() && n == 1 && s[0] == 'E' - '@' && is_mac(dsel))	/* Command-E */
		eject(dsel);
#endif
	else if (f && f->ops->key) {
		/* a burst of keys, one at a time (an escape sequence whole), for
		 * all but the terminal and NugEdit, which take them together */
		if (f->ops == &term_ops || f->flags & WF_KEYS) {
			f->ops->key(f, s, n);
			return;
		}
		while (n > 0 && f == front()) {
			int k = 1;

			if (s[0] == 033 && n >= 3 && s[1] == '[') {
				k = 3;
				while (k < n && k < 6 && !(s[k - 1] >= '@' && s[k - 1] <= '~' && k > 2))
					k++;
			} else if (s[0] == 033 && n >= 2)
				k = 2;
			f->ops->key(f, s, k);
			s += k;
			n -= k;
		}
	}
}

/*
 * The desktop asks to stay in RAM (on): the Lisa's swap takes a process
 * with an oom_score_adj below 0 only when nothing else can go
 * (arch/m68k/68000/lisa/swap.c), and every app waits on the desktop; the
 * out-of-memory killer passes it over too.
 */
static void keep_in(int on)
{
	int fd = open("/proc/self/oom_score_adj", O_WRONLY);

	if (fd >= 0) {
		write(fd, on ? "-500\n" : "0\n", on ? 5 : 2);
		close(fd);
	}
}

/*
 * (No shorter scheduler slice for the desktop: one of 30 ms, under the 40
 * ms tick, froze the real Lisa with Bubbles in play -- the livelock the
 * kernel's 100 ms base slice is there to prevent; see lisa/NOTES.md.)
 */

#ifdef SHADOW
/*
 * The NeXT's screen, from the picture of it we draw on (scr_fb: its own
 * pixels, 16 bits each -- NATIVE): the rectangles that changed copied
 * there (the Color's: as they are; the gray NeXTstation's 2 bits a pixel,
 * each made its gray), then the pointer laid over it -- never in the
 * picture, so nothing drawn takes it off or puts it back, and no arrow is
 * left behind in a window's picture. Where it was, the picture again.
 */
static u8 *nx_scr;
static int nx_line;
static u8 nx_g2[4096];			/* (the gray's: a pixel's 2 bits, by its color) */
static struct rect nx_pr;		/* (where the pointer's shown: empty, nowhere) */
static const struct pshape *nx_ps;

static void nx_copy(struct rect r)
{
	int y, x;

	if (nx_color) {
		r.x0 &= ~1;			/* (longs) */
		r.x1 = (r.x1 + 1) & ~1;
		for (y = r.y0; y < r.y1; y++)
			memcpy(nx_scr + y * nx_line + r.x0 * 2, scr_fb[y * STRIDE].p + r.x0,
			       (r.x1 - r.x0) * 2);
		return;
	}
	for (y = r.y0; y < r.y1; y++) {		/* (8 pixels a word) */
		const pixb *s = scr_fb + y * STRIDE;
		u16 *d = (u16 *)(nx_scr + y * nx_line);

		for (x = r.x0 >> 3; x < (r.x1 + 7) >> 3; x++) {
			const u16 *p = s[x].p;
			int i;
			u16 w = 0;

			for (i = 0; i < 8; i++)
				w = w << 2 | nx_g2[p[i] >> 4];
			d[x] = w;
		}
	}
}

/* the pointer at r (its shape ps), over what's on the screen there */
static void nx_ptr(struct rect r, const struct pshape *ps)
{
	int y, x;

	for (y = max(r.y0, 0); y < min(r.y1, SH); y++) {
		u16 m = ps->mask[y - r.y0], ink = ps->ink[y - r.y0];

		for (x = max(r.x0, 0); x < min(r.x1, SW); x++) {
			u16 bit = 0x8000 >> (x - r.x0);
			u16 c;

			if (!(m & bit))
				continue;
			c = ink & bit ? C_BLACK : C_WHITE;
			if (nx_color)
				*(u16 *)(nx_scr + y * nx_line + x * 2) = c;
			else {
				u8 *d = nx_scr + y * nx_line + (x >> 2);
				int sh = 6 - 2 * (x & 3);

				*d = (*d & ~(3 << sh)) | nx_g2[c >> 4] << sh;
			}
		}
	}
}

static void nx_present(void)
{
	struct rect pr = R(0, 0, 0, 0);
	int i, over = 0;

	if (!nx_scr)
		return;
	if (nx_all) {
		nnxd = 1;
		nxd[0] = R(0, 0, SW, SH);
		nx_all = 0;
	}
	if (ptr_on)
		pr = R(mx - pshape->hx, my - pshape->hy, mx - pshape->hx + 16, my - pshape->hy + 16);
	if (!r_eq(pr, nx_pr) || pshape != nx_ps) {	/* (moved: where it was, the picture) */
		nx_dirty(nx_pr);
		nx_dirty(pr);
	}
	if (!nnxd)
		return;
	for (i = 0; i < nnxd; i++) {
		nx_copy(nxd[i]);
		if (!r_empty(r_and(nxd[i], pr)))
			over = 1;
	}
	nnxd = 0;
	if (over)
		nx_ptr(pr, pshape);
	nx_pr = pr;
	nx_ps = pshape;
}

static void nx_init(void)
{
	int c;

	b_tables();
	for (c = 0; c < 4096; c++) {		/* (the gray: by its brightness) */
		int r = c >> 8, g = (c >> 4) & 15, b = c & 15, l = (r * 5 + g * 9 + b * 2) / 16;

		nx_g2[c] = l >= 13 ? 0 : l >= 8 ? 1 : l >= 3 ? 2 : 3;
	}
}
#endif

#ifdef COLOR8
#include "nugpal8.h"

/* the palette (pal8) put in: always (all), else only where stage 2 hasn't
 * (QEMU's) */
static void pal_put(int all)
{
	static u16 pr[256], pg[256], pb[256];
	struct fb_cmap cm = { 0, 256, pr, pg, pb, NULL };
	int i;

	for (i = 0; i < 256; i++) {
		int r, g, b;

		pal8(i, &r, &g, &b);
		pr[i] = r * 257, pg[i] = g * 257, pb[i] = b * 257;
	}
	/* (stage 2's set them already, through the ROM -- its nugget.rom= on
	 * the command line -- else QEMU's: set through macfb, DAFB's) */
	/* (the PowerPC's: boot601's in the DAC, but offb's own copy -- its
	 * unblank's -- only what's put through it) */
#ifdef __powerpc__
	all = 1;
#endif
	if (all || !strstr(slurp("/proc/cmdline"), "nugget.rom="))
		ioctl(fb_fd, FBIOPUTCMAP, &cm);
}

/* the palette, and DIM's table: each color, halfway to white, its nearest */
static void pal_init(void)
{
	b_tables();
	pal_put(0);
	pal8_dim(dim8);
	{
		int i, r, g, b;

		for (i = 0; i < 256; i++) {
			pal8(i, &r, &g, &b);
			dark8[i] = pal8_near(r * 9 / 16, g * 9 / 16, b * 9 / 16);
		}
	}
	term_colors_init();
}
#endif

int main(int argc, char **argv)
{
	struct fb_fix_screeninfo fix;
	struct termios raw;
	int fbfd, mice, i, keys = 1;
	u8 mbuf[3];
	int mn = 0;
	char *sc = getenv("NUGDESK_SCRIPT");

	(void)argc;
	(void)argv;
	/* (NugTerm's a VT102: what a full-screen program -- vim, htop, nano --
	 * is told, its shells and the rest started from here) */
	setenv("TERM", "vt102", 1);
#ifdef FINDER
	for (i = 0; i < 5; i++) {	/* the disks and the Trash (dicons: not data) */
		strcpy(dicons[i].name, dicon0[i].name);
		dicons[i].path = dicon0[i].path;
		dicons[i].icon = dicon0[i].icon;
		dicons[i].state = dicon0[i].state;
	}
#endif
	keep_in(1);
	tl("start", 0);
	/* one desktop at a time (a second would draw over the first, its
	 * own pointer too) */
	{
		char *p = slurp("/tmp/.nugdesk"), b[16];
		int fd;

		pid_t was = *p ? (pid_t)pnum(&p) : 0;

		if (was && was != getpid() && kill(was, 0) == 0) {	/* (ours: the 1-bit
						 * desktop's, the color one exec'd in its place) */
			say("nugdesk: the desktop is running already\n");
			return 1;
		}
		p = put_num(b, getpid(), 0);
		*p++ = '\n';
		fd = open("/tmp/.nugdesk", O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd >= 0) {
			write(fd, b, p - b);
			close(fd);
		}
	}
	bt("start");
	fb_fd = fbfd = open("/dev/fb0", O_RDWR);
	{
		unsigned long va = 0;

		if (fbfd >= 0 && ioctl(fbfd, MACPLUSFB_VBLADDR, &va) == 0 && va)
			vbl_cnt = (volatile unsigned long *)va;
	}
	if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix)) {
		say("nugdesk: no screen (/dev/fb0)\n");
		return 1;
	}
#ifdef SETWIN
	memcpy(fb_id, fix.id, sizeof(fix.id));	/* (Settings' Display page: the card's name) */
#endif
#ifdef SE30
	/* (the screen needn't start on a page: the SE/30's is 0x40 into its
	 * own -- the mapping's from the page, the screen that far in) */
	{
		unsigned long off = fix.smem_start & 0xFFF;
		u8 *m = mmap(0, fix.smem_len + off, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);

		fb = m == MAP_FAILED ? MAP_FAILED : (pixb *)(m + off);
	}
	rom_map();
#else
	fb = mmap(0, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
#endif
	scr_fb = fb;
	bt(fb == MAP_FAILED ? "screen not mapped" : "screen mapped");
	if (fb == MAP_FAILED) {
		say("nugdesk: can't map the screen\n");
		return 1;
	}
#ifdef SE30
	{	/* (the screen's size as it is: the SE/30's 512 x 342, the LC
		 * 575's 640 x 480 -- 1 bit a pixel, stage 2 sees to that where
		 * it can; another depth, a shell instead) */
		struct fb_var_screeninfo var;

		if (!ioctl(fbfd, FBIOGET_VSCREENINFO, &var)) {
#ifdef COLOR8
#define DEPTH	8
#else
#define DEPTH	1
			/* (the LC 575's in color: the color desktop's, in our place) */
			if (var.bits_per_pixel == 8 && !access("/bin/nugdesk8", X_OK)) {
				close(fbfd);
				execv("/bin/nugdesk8", argv);
			}
#endif
			if (var.bits_per_pixel != DEPTH || var.xres > SW_MAX || var.yres > SH_MAX ||
			    var.xres < 512 || var.yres < 342) {
				char m[120] = "nugdesk: this screen is ";

				*put_num(m + strlen(m), var.xres, 0) = 0;
				ADD(m, " x ");
				*put_num(m + strlen(m), var.yres, 0) = 0;
				ADD(m, " at ");
				*put_num(m + strlen(m), var.bits_per_pixel, 0) = 0;
				ADD(m, DEPTH == 8 ? " bits; the color desktop needs 8 bits, 512 x 342 to 1024 x 768\n" :
				    " bits; the desktop needs 1 bit, 512 x 342 to 1024 x 768\n");
				say(m);
				return 1;
			}
			scr_sw = var.xres & ~7;
			scr_sh = var.yres;
#ifdef COLOR8
			scr_stride = fix.line_length / 8;	/* (in pixb: 8 bytes, 8 pixels) */
#else
			scr_stride = fix.line_length;
#endif
		}
	}
#endif
#ifdef AMIGA
	scr_sh = fix.smem_len / STRIDE;
#endif
#ifdef BOOTTRACE
	{
		char g[80] = "screen ", *q;

		q = put_num(g + 7, SW, 0);
		*q++ = 'x';
		q = put_num(q, SH, 0);
		*q++ = ' ';
		q = put_num(q, STRIDE, 0);
		*q = 0;
		ADD(g, " bytes a row");
		bt(g);
	}
#endif
	stride = STRIDE;		/* (what's drawn on: the screen, to start) */
	surf_w = SW;
	clip = R(0, 0, SW, SH);
	mx = SW / 2;
	my = SH / 2;
#ifdef APPMENUS
	split_x = SW / 2;
#endif
#ifdef SHADOW
	{
		struct fb_var_screeninfo var;

		ioctl(fbfd, FBIOGET_VSCREENINFO, &var);
		nx_scr = (u8 *)fb;
		nx_line = fix.line_length;
		nx_color = var.bits_per_pixel == 16;
		nx_init();
		fb = scr_fb = malloc(SH * STRIDE * sizeof(pixb));	/* (the picture we draw on) */
		if (!fb) {
			say("nugdesk: no memory\n");
			return 1;
		}
		b_white(fb, (long)SH * STRIDE);
	}
#endif
#ifdef COLOR8
	pal_init();
#endif
	bt("icons");
	icons = calloc(I_COUNT, sizeof(*icons));
	if (!icons) {
		say("nugdesk: no memory\n");
		return 1;
	}
	make_icons();
#if defined(MACPLUS) && !defined(NEXT)	/* (the NeXT's ROM has no Chicago) */
	if (!sysfont_chicago())
#elif defined(AMIGA)
	if (!sysfont_topaz())
#endif
		sysfont_6x11();
	bt("fonts");
#ifdef AMIGA
	rom_open(fb, STRIDE, SH);
#endif
#ifdef ROMBENCH
	{
		int fd = open("/dev/ttyS0", O_WRONLY), t, k, i;
		static const char s40[] = "The quick brown fox jumps over the lazy ";
		char line[200], *p;

		{	/* each way against the 68000's own: the same bits? */
			static const int pats[] = { WHITE, BLACK, INVERT, DIM, DESK, GRAY };
			u8 *ref = malloc(STRIDE * SH), *was = malloc(STRIDE * SH), *g = rom_gfx;
			int bad[4] = { 0, 0, 0, 0 }, cnt[4] = { 0, 0, 0, 0 }, n, x, y;
			struct rect old = clip;

			clip = R(0, 0, SW, SH);
			for (i = 0; ref && was && i < STRIDE * SH; i++)
				was[i] = rand() >> 7;
			for (n = 0; ref && was && n < 60; n++) {
				int x0 = rand() % 300, y0 = 40 + rand() % 200, w = 24 + rand() % 300, h = 6 + rand() % 150;
				int nx = rand() % (SW - w), ny = 24 + rand() % (SH - h - 24), pat = pats[n % 6], kind = n < 36 ? 0 : n < 48 ? 1 : 2;

				memcpy(fb, was, STRIDE * SH);
				if (kind == 0) {
					rom_gfx = NULL;
					fill(x0, y0, x0 + w, y0 + h, pat);
				} else if (kind == 1) {
					topaz_off = 1;
					text(x0, y0, s40 + n % 20, n & 1 ? WHITE : BLACK);
				} else {
					for (y = 0; y < h; y++)
						for (x = 0; x < w; x++) {
							int f = (y0 + y) * STRIDE * 8 + x0 + x, o = (ny + y) * STRIDE * 8 + nx + x;

							if (was[f >> 3] & (0x80 >> (f & 7)))
								fb[o >> 3] |= 0x80 >> (o & 7);
							else
								fb[o >> 3] &= ~(0x80 >> (o & 7));
						}
				}
				memcpy(ref, fb, STRIDE * SH);
				memcpy(fb, was, STRIDE * SH);
				rom_gfx = g;
				topaz_off = 0;
				if (kind == 0)
					fill(x0, y0, x0 + w, y0 + h, pat);
				else if (kind == 1)
					text(x0, y0, s40 + n % 20, n & 1 ? WHITE : BLACK);
				else
					rom_copy(&rom_scr, x0, y0, &rom_scr, nx, ny, w, h);
				cnt[kind]++;
				for (i = 143; i < 156; i++)	/* (the console's cursor, blinking there) */
					ref[i * STRIDE] = ((u8 *)fb)[i * STRIDE];
				if (memcmp(ref, fb, STRIDE * SH)) {
					bad[kind]++;
					p = put_num(put_str(line, "differs: kind "), kind, 0);
					p = put_num(put_str(p, " pat "), kind ? 0 : pat, 0);
					p = put_num(put_str(p, " x "), x0, 0);
					p = put_num(put_str(p, " w "), w, 0);
					p = put_num(put_str(p, " y "), y0, 0);
					p = put_num(put_str(p, " h "), h, 0);
					p = put_num(put_str(p, " to "), nx, 0);
					p = put_num(put_str(p, ","), ny, 0);
					{	/* (where: bytes across, rows; how many) */
						int a0 = 999, a1 = 0, c0 = 999, c1 = 0, nd = 0;

						for (i = 0; i < STRIDE * SH; i++)
							if (ref[i] != ((u8 *)fb)[i]) {
								a0 = min(a0, i % STRIDE), a1 = max(a1, i % STRIDE);
								c0 = min(c0, i / STRIDE), c1 = max(c1, i / STRIDE);
								nd++;
							}
						p = put_num(put_str(p, " AT byte "), a0, 0);
						p = put_num(put_str(p, "-"), a1, 0);
						p = put_num(put_str(p, " row "), c0, 0);
						p = put_num(put_str(p, "-"), c1, 0);
						p = put_num(put_str(p, " n "), nd, 0);
					}
					p = put_str(p, "\n");
					write(fd, line, p - line);
				}
			}
			for (i = 0; i < 3; i++) {
				p = put_num(put_str(line, "same bits, kind "), i, 0);
				p = put_num(put_str(p, ": "), cnt[i] - bad[i], 0);
				p = put_num(put_str(p, " of "), cnt[i], 0);
				p = put_str(p, "\n");
				write(fd, line, p - line);
			}
			free(ref);
			free(was);
			clip = old;
		}
		for (t = 0; t < 14; t++) {
			unsigned long v0 = *vbl_cnt, v;

			while (*vbl_cnt == v0)
				;
			v0 = *vbl_cnt;
			for (k = 0; k < 20; k++)
				switch (t) {
				case 0: fill(101, 101, 401, 301, k & 1 ? WHITE : BLACK); break;
				case 1: fill(101, 101, 401, 301, DESK); break;
				case 2: fill(101, 101, 131, 127, k & 1 ? WHITE : BLACK); break;
				case 3: fill(101, 101, 131, 127, DESK); break;
				case 4: text(101, 200, s40, BLACK); break;
				case 5: ftext(104, 230, s40, 40); break;
				case 6: ftext(107, 230, s40, 40); break;
				case 7: rom_copy(&rom_scr, 96, 100, &rom_scr, 104, 97, 304, 200); break;
				case 8: repaint(R(0, 0, SW, SH)); break;
				case 9: fill(101, 101, 131, 107, WHITE); break;
				case 10: frow(0, 300, s40, 40, 0); frow(240, 300, s40, 40, 0); break;
				case 11: frow(3, 300, s40, 40, 0); frow(243, 300, s40, 40, 0); break;
				default: break;
				}
			rom_wait();
			v = *vbl_cnt;
			p = put_num(put_str(line, "bench "), t, 0);
			p = put_num(put_str(p, ": "), (v - v0) * 1000 / 60 / 2, 0);
			p = put_str(p, " tenths of a ms each\n");
			write(fd, line, p - line);
		}
		sleep(4);
	}
#endif
	layout_bar();
	bt("menu bar");
	mice = open("/dev/input/mice", O_RDONLY | O_NONBLOCK);
	if (sc)
		script_load(sc);
	tcgetattr(0, &saved);
	raw = saved;
	cfmakeraw(&raw);
	tcsetattr(0, TCSANOW, &raw);
	vt = open("/dev/tty0", O_RDWR);
#ifndef BOOTTRACE
	ioctl(vt, KDSETMODE, KD_GRAPHICS);
#endif
	signal(SIGPIPE, SIG_IGN);
	{
		struct sigaction sa;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = on_term;	/* (no SA_RESTART: select returns) */
		sigaction(SIGTERM, &sa, NULL);
	}
#ifdef AMIGA
	ap_open();
#endif
#if defined(MACPLUS) && !defined(SHADOW)	/* (the NeXT's: our own pointer, nx_present's) */
	bt("pointer");
	kc_open();
#endif
#ifdef SND_PANEL
	/* (the front panel's buttons, where there are any: the Color Classic's) */
	if ((btn_fd = open("/proc/macplus_buttons", O_RDONLY | O_NONBLOCK | O_CLOEXEC)) >= 0)
		fd_watch(btn_fd, btn_read);
#endif
#ifdef MACDISK
	bt("hfsd");
	hfsd_start();
#endif
#ifdef UNIXHD
	/* (what's kept -- the pattern or picture, the sound ... -- from Nugget
	 * HD's NugPrefs; none, the first picture) */
	bt("prefs");
	hfs_ask(prefs_read, 0, "c", "/hd/NugPrefs/Desktop", "/tmp/.prefs");
#ifdef EDITOR
	bt("network");
	if (!net_up())		/* (the network settings kept: connected so) */
		nw_load(0, 0);
#endif
#endif
#ifdef ROOMCHECK
	again_load();
#endif
#ifdef FINDER
	for (i = 0; i < 5; i++) {	/* (the icons' places, till the ProFile says) */
		dicons[i].x = DIX;
		dicons[i].y = desk_y(i);
	}
#endif
	bt("clock");
	clock_tick();
	bt("paint");
#ifdef BOOTTRACE
	ioctl(vt, KDSETMODE, KD_GRAPHICS);
#endif
	repaint(R(0, 0, SW, SH));
	bt("painted");
	ptr_show();
	bt("pointer shown");
#ifndef BOOTTRACE
	bt_save();
#endif
	tl("painted", 0);
	script_at = now_ms();

	while (!quit) {
		fd_set rd;
		struct timeval tv = { 1, 0 };
		int maxfd = 0, n;
		char buf[256];

		capture_check();
#ifdef APPMENUS
		split_check();		/* (a window at each side, or not now: the bar) */
#endif
		if (cap_drain && !cap_win && mice >= 0) {	/* (a game's had it) */
			u8 junk[48];

			while (read(mice, junk, sizeof(junk)) > 0)
				;
			mn = 0;
			cap_drain = 0;
		}
		FD_ZERO(&rd);
		if (keys)
			FD_SET(0, &rd);
		if (mice >= 0 && !cap_win && !full_c) {	/* (not while a game reads it, or has the screen) */
			FD_SET(mice, &rd);
			maxfd = mice;
		}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops == &term_ops) {
				struct term *t = wins[i]->data;

				FD_SET(t->fd, &rd);
				maxfd = max(maxfd, t->fd);
			}
		for (i = 0; i < NWATCH; i++)
			if (watch[i].read) {
				FD_SET(watch[i].fd, &rd);
				maxfd = max(maxfd, watch[i].fd);
			}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops->tick && (wins[i]->ops != &aw_ops || aw_due(wins[i])) &&
			    (wins[i]->ops != &term_ops || term_due(wins[i]))) {
				tv.tv_sec = 0;
				tv.tv_usec = EYES_MS * 1000;
			}
		if (sw_end) {			/* (a test script's sweep: its steps) */
			tv.tv_sec = 0;
			tv.tv_usec = 16000;
		}
		if (eyes_pend) {		/* (the pupils' last move, still to draw) */
			eyes_pend = 0;
			if (tv.tv_sec || tv.tv_usec > EYES_GAP * 1000) {
				tv.tv_sec = 0;
				tv.tv_usec = EYES_GAP * 1000;
			}
		}
#ifdef APPDISK
		if (sub_pend >= 0) {		/* (a submenu to open soon) */
			long long d = sub_at - now_ms();

			if (d < 0)
				d = 0;
			if (tv.tv_sec || tv.tv_usec > d * 1000) {
				tv.tv_sec = 0;
				tv.tv_usec = d * 1000;
			}
		}
#endif
#ifdef FINDER
		if (ren.pend) {			/* (a rename to start soon) */
			tv.tv_sec = 0;
			tv.tv_usec = 100000;
		}
#endif
		if (menu_pre_pending() && (tv.tv_sec || tv.tv_usec > 500000)) {
			tv.tv_sec = 0;		/* (menus still to draw ahead) */
			tv.tv_usec = 500000;
		}
#ifdef COLOR8
		if (dkb_name[0] && (tv.tv_sec || tv.tv_usec > 30000)) {	/* (a bounce's next step) */
			tv.tv_sec = 0;
			tv.tv_usec = 30000;
		}
#endif
		if (move_held) {		/* (a move held back: sent soon) */
			move_held = 0;
			if (tv.tv_sec || tv.tv_usec > 30000) {
				tv.tv_sec = 0;
				tv.tv_usec = 30000;
			}
		}
#ifdef KEYLOG
		/* (NUGDESK_TESTKEYS="AT EVERY TEXT": typed here, from second AT
		 * on, a key every EVERY ms) */
		{
			static const char *tk;
			static long long tk_at, tk_every;

			if (!tk && getenv("NUGDESK_TESTKEYS")) {
				char *e;

				tk_at = strtol(getenv("NUGDESK_TESTKEYS"), &e, 10) * 1000;
				tk_every = strtol(e, &e, 10);
				tk = e + 1;
			}
			if (tk && *tk) {
				long long d = tk_at - now_ms();

				if (d <= 0) {
					int k = *tk == 033 && tk[1] && tk[2] ? 3 : 1;	/* (an arrow whole) */

					kl_t0 = kl_now();
					scr_fb[63] ^= 0xff;
					keys_to_front(tk, k);
					tk += k;
					kl_app = nwins && wins[nwins - 1]->ops == &aw_ops;
					if (!kl_app)
						kl_done("desk");
					tk_at += tk_every;
					d = tk_every;
				}
				if (d < 1000 && (tv.tv_sec || tv.tv_usec > d * 1000)) {
					tv.tv_sec = 0;
					tv.tv_usec = d * 1000;
				}
			}
		}
#endif
		if (script) {
			long long d = script_at - now_ms();

			if (d < 0)
				d = 0;
			if (d < 1000 && (tv.tv_sec || tv.tv_usec > d * 1000)) {	/* (a sooner one kept) */
				tv.tv_sec = 0;
				tv.tv_usec = d * 1000;
			}
		}
#ifdef SND_PANEL
		if (osd_until) {	/* (the buttons' box: gone when it's time) */
			long long d = osd_until - now_ms();

			if (d < 0)
				d = 0;
			if (d < 1000 && (tv.tv_sec || tv.tv_usec > d * 1000)) {
				tv.tv_sec = 0;
				tv.tv_usec = d * 1000;
			}
		}
#endif
		if (glass_due) {	/* (a terminal seen through waits to be drawn: soon) */
			glass_due = 0;
			tv.tv_sec = 0;
			tv.tv_usec = 100000;
		}
		n = poll_set(maxfd, &rd, &tv);
		loop_ms = now_ms();
#ifdef SND_PANEL
		if (osd_until && loop_ms >= osd_until)
			osd_hide();
#endif
		{	/* (a second of nothing: a menu drawn ahead) */
			static long long busy_at;

			if (n != 0)
				busy_at = loop_ms;
			else if (loop_ms - busy_at >= 1000 && menu_pre_pending())
				menu_prerender();
		}
		if (going_down)
			shutdown_notice();
		if (n < 0 && errno != EINTR) {
			char e[32];

			put_num(put_str(e, "nugdesk: select failed, errno "), errno, 0);
			say(e);
			say("\n");
			break;
		}
		if (n > 0 && mice >= 0 && FD_ISSET(mice, &rd)) {
			u8 mb[48];
			int k, j, x = mx, y = my, b = button, moved = 0;

			/* PS/2 packets: buttons, dx, dy (up) -- all that's waiting
			 * in one read (a byte a read was four system calls a
			 * packet, ~6 ms on the Lisa), the pointer moved once to
			 * where they end (but where the button changes: there) */
			while ((k = read(mice, mb, sizeof(mb))) > 0) {
				for (j = 0; j < k; j++) {
					u8 c = mb[j];

					if (mn == 0 && !(c & 8))
						continue;
					mbuf[mn++] = c;
					if (mn < 3)
						continue;
					mn = 0;
					/* (mousedev starts a packet as the button changes,
					 * and adds the moves after it to that packet: the
					 * change first, where the pointer was, then the
					 * moves -- else a click on a menu's title, the mouse
					 * moved on while it drew, let go over an item) */
					if ((mbuf[0] & 1) != b) {
						if (moved)
							pointer_to(x, y, b);
						b = mbuf[0] & 1;
						pointer_to(mx, my, b);
						x = mx, y = my;
						moved = 0;
					}
					x += (signed char)mbuf[1];
					y -= (signed char)mbuf[2];
#ifdef MACPLUS
					if (kc && !kc_user)	/* (the kernel's moved it already) */
						x = kc->x, y = kc->y;
#endif
#ifdef AMIGA
					x = ap->x, y = ap->y;
#endif
					moved = 1;
				}
				if (k < (int)sizeof(mb))
					break;		/* (all of it: no read to find out) */
			}
#ifdef AMIGA
			ap_moved = 1;
#endif
			if (moved)
				pointer_to(x, y, b);
#ifdef AMIGA
			ap_moved = 0;
#endif
			ptr_show();	/* (at once: not after the rest of the loop) */
		}
		for (i = 0; n > 0 && i < NWATCH; i++)
			if (watch[i].read && FD_ISSET(watch[i].fd, &rd))
				watch[i].read();
		if (n > 0 && keys && FD_ISSET(0, &rd)) {
			int k = read(0, buf, sizeof(buf));

			if (k == 0)
				keys = 0;	/* (no keyboard: /dev/null, a test) */
			else if (k > 0) {
#ifdef KEYLOG
				kl_t0 = kl_now();
				scr_fb[63] ^= 0xff;	/* (a mark: MAME's frames) */
#endif
				keys_to_front(buf, k);
#ifdef KEYLOG
				kl_app = nwins && wins[nwins - 1]->ops == &aw_ops;
				if (!kl_app)
					kl_done("desk");
#endif
			}
		}
		for (i = 0; n > 0 && i < nwins; i++) {
			struct win *w = wins[i];
			struct term *t = w->data;
			int k, j;

			if (w->ops != &term_ops || !FD_ISSET(t->fd, &rd))
				continue;
			k = read(t->fd, buf, sizeof(buf));
			if (k <= 0 && errno != EAGAIN) {	/* its shell is gone */
				t->pid = 0;
				win_close(w);
				break;
			}
			for (j = 0; j < k; j++)
				term_put(w, buf[j]);
		}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops == &term_ops)
				term_flush(wins[i]);
		{
			pid_t p;
			int st;

			while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
				job_reaped(p, st);
				app_reaped(p, st);
			}
		}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops->tick)
				wins[i]->ops->tick(wins[i]);
#ifdef APPDISK
		sub_tick();		/* (before a script's next move: as a hand's pause) */
#endif
		script_step();
#ifdef FINDER
		ren_tick();
#endif
		clock_tick();
#ifdef COLOR8
		dock_tick();
		dock_anim();
#endif
#ifdef MACDISK
		floppy_tick();
#endif
#ifdef EDITOR
		tray_check();
#endif
		leases_check();
#ifdef FINDER
		grp_step();		/* (several dropped: the next) */
#endif
#ifdef APPMENUS
		bar_check();
#ifdef APPDISK
		if (launch_wait && now_ms() - launch_t > 120000)
			launch_wait_done();	/* (no window yet: not kept waiting) */
#endif
#endif
		ptr_show();
	}
#ifdef ROOMCHECK
	/*
	 * Free Memory: the desktop started again, the screen left as it is
	 * (no windows closed one by one, no console between: the new one
	 * draws over it) -- its apps and terminals ended, the kept copies
	 * deleted, every file closed.
	 */
	if (again) {
		apps_stop();
		hfsd_stop();
		pfc_room();
		tcsetattr(0, TCSANOW, &saved);
		unlink("/tmp/.nugdesk");
		for (i = 3; i < 64; i++)
			close(i);
		unsetenv("NUGDESK_SCRIPT");
		execl("/bin/nugdesk", "nugdesk", (char *)0);
		restore();	/* (not there: as Quit) */
		return 1;
	}
#endif
	while (nwins)
		win_close(wins[nwins - 1]);
	apps_stop();
#ifdef MACDISK
	hfsd_stop();		/* (the floppies' changes out) */
#endif
	restore();
	unlink("/tmp/.nugdesk");
#ifdef MACPLUS
	if (after_quit)		/* (Close Desktop, in NuggetInstall) */
		execl("/bin/sh", "sh", "-c", after_quit, (char *)0);
#endif
	return 0;
}
