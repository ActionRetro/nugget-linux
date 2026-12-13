/*
 * hfsd: Mac (HFS) floppies for nugdesk, the desktop (an applet of hfsutil,
 * sharing its libhfs). nugdesk runs it as a helper on two pipes and asks
 * for one thing at a time; the floppy's slow work happens here, and the
 * desktop goes on meanwhile.
 *
 * A request is a line, its fields split by tabs; so is each answer, its
 * first field the request's letter. A place (LOC) is a Unix path ("/tmp/x")
 * or a drive's Mac path: "@0Untitled:Folder" (@, the drive 0 internal or 1
 * external -- or the HD20 there, /dev/hd0 -- then the path, starting with
 * the volume's name).
 *
 *   m D            mount: "m ok NAME LOCKED", "m nug" (a Nugget Linux
 *                  disk), "m bad WHY"
 *   u D            unmount (the changes written): "u ok"
 *   l LOC          list a folder: "e K TYPE CREATOR SIZE NAME" for each
 *                  (K d folder, t text, a application, f anything else),
 *                  then "l ok", or "l err WHY"
 *   c FROM TO      copy a file or folder (TO: the new one's place) between
 *                  any two places, at least one a Mac disk; text gets its
 *                  line ends and its type changed: "c ok", "c err WHY"
 *   x LOC          delete a file or folder (and what's in it): "x ok"...
 *   k LOC          a new folder: "k ok"...
 *   r LOC NEW      rename or move it on its disk: "r ok"...
 *   s LOC          what's there: "s d", "s f", or "s -"
 *   f D            write out what's changed (libhfs's, then the driver's):
 *                  "f ok"
 *   v D NAME       initialize: an empty Mac disk (formatted first if it
 *                  must be): "v ok", "v err WHY"
 *   j D            unmount and eject: "j ok"
 *   g LOC OFF LEN TO  part of a Mac file (LEN bytes from OFF) into a Unix
 *                  file: "g ok N" (N read), "g err WHY" -- a Game Boy
 *                  cartridge's bank, read as it's wanted
 *   p LOC          where a Mac file's data is on its disk, to be read there
 *                  straight (a Game Boy cartridge's banks): "e START COUNT"
 *                  for each run of it (512-byte blocks), then "p ok DEVICE
 *                  SIZE", or "p err WHY"
 *   b FROM TO      copy a file as it is (binary: no line ends changed,
 *                  BINA), FROM Unix, TO a Mac disk: "b ok", "b err WHY"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/fd.h>
#include "libhfs.h"	/* (hfs.h, and libhfs's own: the "p" request's blocks) */
#include "file.h"

static hfsvol *vol[2];
static char line[512];
static char *buf;		/* 4 KB, for copies */

/* drive 1: the external floppy, or the HD20 (/dev/hd0) on that port */
/* (the "p" request's: a file's block, where it is on the disk -- libhfs's
 * f_doblock, given this instead of reading it) */
static unsigned long blk_where;

static int blk_at(hfsvol *v, unsigned int anum, unsigned int index, block *bp)
{
	(void)bp;
	blk_where = v->vstart + v->mdb.drAlBlSt + (unsigned long)anum * v->lpa + index;
	return 0;
}

static const char *dev_of(int d)
{
	if (d && !access("/dev/hd0", F_OK))	/* (before an external floppy) */
		return "/dev/hd0";
	return d ? "/dev/fd1" : "/dev/fd0";
}

static void why(char *out, int n)
{
	int e = errno;

	snprintf(out, n, "%s%s%s", hfs_error ? hfs_error : "", hfs_error && e ? ": " : "",
		 e ? strerror(e) : "");
	if (!out[0])
		snprintf(out, n, "it couldn't be done");
	hfs_error = NULL;
}

static void fail(char c)
{
	char w[100];

	why(w, sizeof(w));
	printf("%c\terr\t%s\n", c, w);
}

/* a place: its drive (-1 Unix), and its path */
static int place(const char *loc, const char **path)
{
	if (loc[0] == '@' && (loc[1] == '0' || loc[1] == '1')) {
		*path = loc + 2;
		return loc[1] - '0';
	}
	*path = loc;
	return -1;
}

static int hfs_place(const char *loc, const char **path, char c)
{
	int d = place(loc, path);

	if (d >= 0 && !vol[d]) {
		printf("%c\terr\tthat disk isn't in\n", c);
		return -2;
	}
	return d;
}

static void unmount(int d)
{
	int fd;

	if (!vol[d])
		return;
	hfs_umount(vol[d]);
	vol[d] = NULL;
	fd = open(dev_of(d), O_RDONLY | O_NONBLOCK);
	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
}

static void do_mount(int d)
{
	hfsvolent ve;
	char hdr[16];
	int fd;

	unmount(d);
	hfs_error = NULL;
	errno = 0;
	vol[d] = hfs_mount(dev_of(d), 0, HFS_MODE_ANY);
	if (vol[d] && hfs_vstat(vol[d], &ve) == 0) {
		printf("m\tok\t%s\t%d\n", ve.name, (ve.flags & HFS_ISLOCKED) != 0);
		return;
	}
	if (vol[d]) {
		hfs_umount(vol[d]);
		vol[d] = NULL;
	}
	/* a Nugget Linux floppy: its loader's header at 0xA00 */
	fd = open(dev_of(d), O_RDONLY);
	if (fd >= 0 && lseek(fd, 0xA00, SEEK_SET) == 0xA00 && read(fd, hdr, 16) == 16 &&
	    !memcmp(hdr, "MacPlusLinux", 12)) {
		close(fd);
		printf("m\tnug\n");
		return;
	}
	if (fd >= 0)
		close(fd);
	fail('m');
}

static int is_textish(const char *name)
{
	const char *dot = strrchr(name, '.');

	return dot && (!strcmp(dot, ".txt") || !strcmp(dot, ".c") || !strcmp(dot, ".h") ||
		       !strcmp(dot, ".sh") || !strcmp(dot, ".md"));
}

static void do_list(const char *loc)
{
	const char *p;
	int d = hfs_place(loc, &p, 'l');
	hfsdir *dir;
	hfsdirent e;

	if (d < 0) {
		if (d == -1)
			printf("l\terr\tnot a Mac disk\n");
		return;
	}
	dir = hfs_opendir(vol[d], p);
	if (!dir) {
		fail('l');
		return;
	}
	while (hfs_readdir(dir, &e) == 0) {
		char k = 'f';

		if (e.fdflags & HFS_FNDR_ISINVISIBLE)
			continue;
		if (e.flags & HFS_ISDIR)
			k = 'd';
		else if (!strcmp(e.u.file.type, "TEXT"))
			k = 't';
		else if (!strcmp(e.u.file.type, "APPL"))
			k = 'a';
		printf("e\t%c\t%s\t%s\t%lu\t%s\n", k, k == 'd' ? "" : e.u.file.type,
		       k == 'd' ? "" : e.u.file.creator,
		       k == 'd' ? 0UL : (unsigned long)e.u.file.dsize, e.name);
	}
	hfs_closedir(dir);
	printf("l\tok\n");
}

/* what's at a place: 'd' a folder, 'f' a file (its Mac type in type), 0 none */
static int kind_of(int d, const char *p, char *type, char *creator)
{
	hfsdirent e;
	struct stat st;

	type[0] = creator[0] = 0;
	if (d >= 0) {
		if (hfs_stat(vol[d], p, &e))
			return 0;
		if (e.flags & HFS_ISDIR)
			return 'd';
		strcpy(type, e.u.file.type);
		strcpy(creator, e.u.file.creator);
		return 'f';
	}
	if (lstat(p, &st))
		return 0;
	return S_ISDIR(st.st_mode) ? 'd' : 'f';
}

static const char *last(int d, const char *p)
{
	const char *s = strrchr(p, d >= 0 ? ':' : '/');

	return s ? s + 1 : p;
}

/* a file's data; line ends: 1 LF to CR, 2 CR to LF, 0 as they are */
static int copy_file(int fd_, const char *fp, int td, const char *tp, const char *type,
		     const char *creator, int conv)
{
	hfsfile *ih = NULL, *oh = NULL;
	int ifd = -1, ofd = -1, ok = 1, i;
	long n;

	if (fd_ >= 0)
		ih = hfs_open(vol[fd_], fp);
	else
		ifd = open(fp, O_RDONLY);
	if (td >= 0)
		oh = hfs_create(vol[td], tp, type, creator);
	else {
		/* one of the desktop's apps (APPL, NUGL: an apps floppy's) can be
		 * run; and made at its full size first, so ramfs keeps it in one
		 * piece and its code runs from it in place (as pfs does) */
		int app = type && creator && !strcmp(type, "APPL") && !strcmp(creator, "NUGL");
		hfsdirent e;

		ofd = open(tp, O_WRONLY | O_CREAT | O_TRUNC, app ? 0755 : 0644);
		if (ofd >= 0 && ih && app && hfs_stat(vol[fd_], fp, &e) == 0)
			ftruncate(ofd, e.u.file.dsize);
	}
	if ((!ih && ifd < 0) || (!oh && ofd < 0))
		ok = 0;
	while (ok) {
		n = ih ? (long)hfs_read(ih, buf, 4096) : read(ifd, buf, 4096);
		if (n <= 0) {
			ok = n == 0;
			break;
		}
		for (i = 0; conv && i < n; i++)
			if (conv == 1 && buf[i] == '\n')
				buf[i] = '\r';
			else if (conv == 2 && buf[i] == '\r')
				buf[i] = '\n';
		if ((oh ? (long)hfs_write(oh, buf, n) : write(ofd, buf, n)) != n)
			ok = 0;
	}
	if (ok && ih && oh) {		/* Mac to Mac: the resource fork too */
		hfs_setfork(ih, 1);
		hfs_setfork(oh, 1);
		while ((n = hfs_read(ih, buf, 4096)) > 0)
			if ((long)hfs_write(oh, buf, n) != n) {
				ok = 0;
				break;
			}
	}
	if (ih)
		hfs_close(ih);
	if (ifd >= 0)
		close(ifd);
	if (oh && hfs_close(oh) < 0)
		ok = 0;
	if (ofd >= 0 && close(ofd) < 0)
		ok = 0;
	return ok;
}

static void join(char *out, int n, int d, const char *dir, const char *name)
{
	int l = strlen(dir);

	if (d >= 0)
		snprintf(out, n, "%s%s%s", dir, l && dir[l - 1] == ':' ? "" : ":", name);
	else
		snprintf(out, n, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", name);
}

/* names in a folder, for copying and deleting it: malloc'd, NUL-separated */
static char *names_in(int d, const char *p, int *count)
{
	char *list = NULL;
	int len = 0, cap = 0, k;
	const char *nm;

	*count = 0;
	if (d >= 0) {
		hfsdir *dir = hfs_opendir(vol[d], p);
		hfsdirent e;

		if (!dir)
			return NULL;
		while (hfs_readdir(dir, &e) == 0) {
			nm = e.name;
			k = strlen(nm) + 1;
			if (len + k > cap) {
				char *nl = realloc(list, cap = (cap + k) * 2);

				if (!nl)
					break;
				list = nl;
			}
			memcpy(list + len, nm, k);
			len += k;
			(*count)++;
		}
		hfs_closedir(dir);
	} else {
		DIR *dir = opendir(p);
		struct dirent *de;

		if (!dir)
			return NULL;
		while ((de = readdir(dir))) {
			if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
				continue;
			nm = de->d_name;
			k = strlen(nm) + 1;
			if (len + k > cap) {
				char *nl = realloc(list, cap = (cap + k) * 2);

				if (!nl)
					break;
				list = nl;
			}
			memcpy(list + len, nm, k);
			len += k;
			(*count)++;
		}
		closedir(dir);
	}
	return list;
}

static int copy_tree(int fd_, const char *fp, int td, const char *tp)
{
	char type[8], creator[8];
	int k = kind_of(fd_, fp, type, creator);

	if (!k)
		return 0;
	if (k == 'd') {
		char *list, *nm, sub[300], to[300];
		int n, i, ok = 1;

		if (td >= 0 ? hfs_mkdir(vol[td], tp) < 0 : mkdir(tp, 0755) < 0)
			return 0;
		list = names_in(fd_, fp, &n);
		for (i = 0, nm = list; ok && i < n; i++, nm += strlen(nm) + 1) {
			join(sub, sizeof(sub), fd_, fp, nm);
			join(to, sizeof(to), td, tp, nm);
			ok = copy_tree(fd_, sub, td, to);
		}
		free(list);
		return ok;
	}
	if (fd_ >= 0 && td >= 0)
		return copy_file(fd_, fp, td, tp, type, creator, 0);
	if (td >= 0) {			/* to a Mac disk */
		const char *nm = last(fd_, fp), *tn = last(td, tp);	/* (a .pntg either end:
									 * FrogSurf's picture, from its own file) */
		int text = is_textish(nm), l = strlen(nm);
		struct stat st;

		if (!text && !stat(fp, &st) && !(st.st_mode & 0111)) {
			int f = open(fp, O_RDONLY), n = f >= 0 ? read(f, buf, 512) : -1, j;

			text = n >= 0;
			for (j = 0; j < n; j++)
				if (!buf[j])
					text = 0;
			if (f >= 0)
				close(f);
		}
		if ((l > 5 && !strcasecmp(nm + l - 5, ".pntg")) ||
		    (strlen(tn) > 5 && !strcasecmp(tn + strlen(tn) - 5, ".pntg")))
			return copy_file(fd_, fp, td, tp, "PNTG", "MPNT", 0);
		return copy_file(fd_, fp, td, tp, text ? "TEXT" : "????", text ? "ttxt" : "????",
				 text ? 1 : 0);
	}
	if (fd_ >= 0)			/* from a Mac disk (its type and creator: an app of ours?) */
		return copy_file(fd_, fp, td, tp, type, creator, !strcmp(type, "TEXT") ? 2 : 0);
	return copy_file(fd_, fp, td, tp, NULL, NULL, 0);
}

static int delete_tree(int d, const char *p)
{
	char type[8], creator[8];
	int k = kind_of(d, p, type, creator);

	if (!k)
		return 0;
	if (k == 'd') {
		char *list, *nm, sub[300];
		int n, i, ok = 1;

		list = names_in(d, p, &n);
		for (i = 0, nm = list; ok && i < n; i++, nm += strlen(nm) + 1) {
			join(sub, sizeof(sub), d, p, nm);
			ok = delete_tree(d, sub);
		}
		free(list);
		if (!ok)
			return 0;
		return d >= 0 ? hfs_rmdir(vol[d], p) == 0 : rmdir(p) == 0;
	}
	return d >= 0 ? hfs_delete(vol[d], p) == 0 : unlink(p) == 0;
}

static void do_flush(int d)
{
	int fd;

	if (vol[d])
		hfs_flush(vol[d]);
	fd = open(dev_of(d), O_RDONLY | O_NONBLOCK);
	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
}

/* an empty Mac disk: just the volume, if the disk was formatted before;
 * else every track written first (the driver formats as it writes) */
static void do_init(int d, const char *name)
{
	int fd, n, ok = 1;

	unmount(d);
	hfs_error = NULL;
	errno = 0;
	if (hfs_format(dev_of(d), 0, 0, name, 0, NULL) == 0) {
		printf("v\tok\n");
		return;
	}
	memset(buf, 0, 4096);
	fd = open(dev_of(d), O_WRONLY);
	if (fd < 0)
		ok = 0;
	for (n = 0; ok && n < 819200 / 4096; n++)
		if (write(fd, buf, 4096) != 4096)
			ok = 0;
	if (fd >= 0 && close(fd) < 0)
		ok = 0;
	if (ok && hfs_format(dev_of(d), 0, 0, name, 0, NULL) < 0)
		ok = 0;
	if (ok)
		printf("v\tok\n");
	else
		fail('v');
}

int hfsd_main(int argc, char *argv[])
{
	char *f[5];
	int n, d, d2;
	const char *p, *p2;

	(void)argc;
	(void)argv;
	setvbuf(stdout, NULL, _IOLBF, 0);
	buf = malloc(4096);
	if (!buf)
		return 1;
	while (fgets(line, sizeof(line), stdin)) {
		line[strcspn(line, "\n")] = 0;
		for (n = 0, f[0] = line; n < 5; ) {
			char *t = strchr(f[n], '\t');

			n++;
			if (!t)
				break;
			*t = 0;
			if (n < 5)
				f[n] = t + 1;
		}
		while (n < 5)
			f[n++] = "";
		d = f[1][0] == '1' || (f[1][0] == '@' && f[1][1] == '1');	/* ("1", or an app's "@1") */
		errno = 0;
		hfs_error = NULL;
		switch (f[0][0]) {
		case 'm':
			do_mount(d);
			break;
		case 'u':
			unmount(d);
			printf("u\tok\n");
			break;
		case 'l':
			do_list(f[1]);
			break;
		case 'c':
			if ((d = hfs_place(f[1], &p, 'c')) == -2 || (d2 = hfs_place(f[2], &p2, 'c')) == -2)
				break;
			if (copy_tree(d, p, d2, p2))
				printf("c\tok\n");
			else
				fail('c');
			break;
		case 'x':
			if ((d = hfs_place(f[1], &p, 'x')) == -2)
				break;
			if (delete_tree(d, p))
				printf("x\tok\n");
			else
				fail('x');
			break;
		case 'k':
			if ((d = hfs_place(f[1], &p, 'k')) == -2)
				break;
			if (d >= 0 ? hfs_mkdir(vol[d], p) == 0 : mkdir(p, 0755) == 0)
				printf("k\tok\n");
			else
				fail('k');
			break;
		case 'r':
			if ((d = hfs_place(f[1], &p, 'r')) == -2 || (d2 = hfs_place(f[2], &p2, 'r')) == -2)
				break;
			if (d >= 0 ? hfs_rename(vol[d], p, p2) == 0 : rename(p, p2) == 0)
				printf("r\tok\n");
			else
				fail('r');
			break;
		case 's': {
			char t[8], c[8];
			int k;

			if ((d = hfs_place(f[1], &p, 's')) == -2)
				break;
			k = kind_of(d, p, t, c);
			printf("s\t%c\n", k ? k : '-');
			break;
		}
		case 'g': {
			hfsfile *ih;
			long off = atol(f[2]), len = atol(f[3]), got = 0;
			int ofd;

			if ((d = hfs_place(f[1], &p, 'g')) == -2)
				break;
			if (d < 0 || !(ih = hfs_open(vol[d], p))) {
				fail('g');
				break;
			}
			ofd = open(f[4], O_WRONLY | O_CREAT | O_TRUNC, 0644);
			if (ofd < 0 || hfs_seek(ih, off, HFS_SEEK_SET) != off) {
				if (ofd >= 0)
					close(ofd);
				hfs_close(ih);
				fail('g');
				break;
			}
			while (got < len) {
				char buf[2048];
				long n = hfs_read(ih, buf, len - got < (long)sizeof(buf) ? len - got : (long)sizeof(buf));

				if (n <= 0 || write(ofd, buf, n) != n)
					break;
				got += n;
			}
			close(ofd);
			hfs_close(ih);
			printf("g\tok\t%ld\n", got);
			break;
		}
		case 'p': {
			hfsfile *ih;
			unsigned long nb, b, run0 = 0, runn = 0, size;

			if ((d = hfs_place(f[1], &p, 'p')) == -2)
				break;
			if (d < 0 || !(ih = hfs_open(vol[d], p))) {	/* (its size too: one look in
									 * the catalog, not two) */
				fail('p');
				break;
			}
			size = ih->cat.u.fil.filLgLen;
			nb = (size + 511) / 512;
			/* (its first extents, the catalog's: where a file
			 * written in one go all is -- each block asked
			 * for, f_doblock, was most of a second for 40 KB) */
			for (b = 0, n = 0; n < 3 && b < nb; n++) {
				hfsvol *v = vol[d];
				unsigned long at = v->vstart + v->mdb.drAlBlSt +
						   (unsigned long)ih->ext[n].xdrStABN * v->lpa;
				unsigned long k = (unsigned long)ih->ext[n].xdrNumABlks * v->lpa;

				if (!k)
					break;
				if (k > nb - b)
					k = nb - b;
				if (runn && at == run0 + runn)
					runn += k;
				else {
					if (runn)
						printf("e\t%lu\t%lu\n", run0, runn);
					run0 = at, runn = k;
				}
				b += k;
			}
			for (; b < nb; b++) {	/* (the rest, a block at a time) */
				unsigned long at;

				blk_where = ~0UL;
				if (f_doblock(ih, b, NULL, blk_at) < 0 || blk_where == ~0UL)
					break;
				at = blk_where;
				if (runn && at == run0 + runn)
					runn++;
				else {
					if (runn)
						printf("e\t%lu\t%lu\n", run0, runn);
					run0 = at, runn = 1;
				}
			}
			hfs_close(ih);
			if (b < nb) {
				fail('p');
				break;
			}
			if (runn)
				printf("e\t%lu\t%lu\n", run0, runn);
			printf("p\tok\t%s\t%lu\n", dev_of(d), size);
			break;
		}
		case 'b':
			if ((d = hfs_place(f[1], &p, 'b')) == -2 || (d2 = hfs_place(f[2], &p2, 'b')) == -2)
				break;
			if (d < 0 && d2 >= 0 && copy_file(d, p, d2, p2, "BINA", "????", 0))
				printf("b\tok\n");
			else
				fail('b');
			break;
		case 'f':
			do_flush(d);
			printf("f\tok\n");
			break;
		case 'v':
			if (!strcmp(dev_of(d), "/dev/hd0"))	/* (what we booted from) */
				printf("v\terr\tthe hard disk isn't erased from here\n");
			else
				do_init(d, f[2][0] ? f[2] : "Untitled");
			break;
		case 'j': {
			int fd;

			unmount(d);
			fd = open(dev_of(d), O_RDONLY | O_NONBLOCK);
			if (fd >= 0) {
				ioctl(fd, FDEJECT, 0);
				close(fd);
			}
			printf("j\tok\n");
			break;
		}
		default:
			printf("?\terr\tno such request\n");
		}
	}
	unmount(0);
	unmount(1);
	return 0;
}
