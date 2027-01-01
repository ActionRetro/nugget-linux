/*
 * pfs: files on the ProFile (the Lisa's). /dev/profile, the disk after the
 * boot area and before the swap area (1.75 MB on a 5 MB ProFile), holds a
 * small filesystem of our own: no block layer or filesystem in the kernel
 * (Minix and the block layer were 134 KB of it, and the Lisa has ~150 KB
 * free with the desktop up).
 *
 *   pfs -s             for nugdesk: hfsd's protocol (hfs/hfsd.c) on stdin
 *                      and stdout, the ProFile as drive 0 ("@0ProFile:x:y")
 *   pfs ls [DIR]       the shell's: a folder's files
 *   pfs get FILE [TO]  a file or folder, out to TO (or here)
 *   pfs put FROM [TO]  one in (TO a folder there, or its new name)
 *   pfs rm FILE        deleted (a folder, with what's in it)
 *   pfs mkdir DIR
 *   pfs mv FILE NEW
 *   pfs df             the space used and free
 *   pfs format         everything erased: an empty ProFile
 *   (the shell's paths: "notes/todo.txt", from the top, / between names)
 *
 * The format, in 512-byte blocks:
 *   block 0   the superblock: struct sb
 *   1 ...     the block map: a u16 a block (0 free, END a file's last,
 *             RSV the superblock's and the map's, else the next block)
 *   root ...  the top folder, as any folder: a chain of blocks of
 *             struct ent, 8 a block (an empty name: a free slot)
 * A file is its chain of blocks; an empty one has none (first 0). Writes go
 * data, map, then the folder's entry: a file half written is lost space at
 * worst, never a broken folder. sb.gen counts changes: the desktop's pfs
 * and the shell's take turns (a lock file in /tmp), and each reads the map
 * again when the other has changed it.
 */
#include <string.h>
#ifdef AMIGA
#include <stdlib.h>
#endif
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <sys/mman.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define BS	512
#define END	0xffff
#define RSV	0xfffe
#define MAGIC	"NUGPFS1"
/*
 * On the Amiga (-DAMIGA, amiga/), the disk's a floppy, in either drive: the
 * first of DF1: and DF0: with files of ours on it, looked for at each "m".
 * Disks come and go, and may be locked; a blank one's never formatted
 * without being told to.
 */
#ifdef AMIGA
#define DISK	"Disk"
/* (the hard disk's partition, if there's no floppy of ours in; or only the
 * one the shell's PFS says: PFS=/dev/hd0 pfs ls) */
#define NDEVS	3
static const char *devs[NDEVS] = { "/dev/fd1", "/dev/fd0", "/dev/hd0" };
#else
#define DISK	"ProFile"
#define DEV	"/dev/profile"
#endif
#define LOCK	"/tmp/.pfs"

struct sb {
	char magic[8];
	u32 nblocks, gen;
	u16 map_blocks, root;
	char name[32];
};

struct ent {
	char name[48];
	u32 size;
	u16 first, mode;	/* mode: the Unix one's 0777 */
	u8 kind;		/* 'd' folder, 't' text, 'a' a program, 'f' a file */
	u8 pad[7];
};
#define EPB	(BS / (int)sizeof(struct ent))

/* where an entry is: its folder's block and slot (blk 0: the top folder,
 * which has no entry) */
struct at {
	u16 blk;
	int slot;
	u16 dir;	/* its folder's first block */
	struct ent e;
};

static int dev = -1;
static struct sb sb;
static u16 *map;
static u8 *dirty;	/* the map's blocks changed */
static u16 hint;
static u8 blk[BS], io[BS];
static char why[80];

static int err(const char *w);

/* memory for the map (mmap: malloc brings sysconf, and stdio with it) */
static void *get(u32 n)
{
	void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (p == MAP_FAILED)
		return NULL;
	memset(p, 0, n);
	return p;
}

static void map_free(void)
{
	if (map)
		munmap(map, sb.map_blocks * BS);
	if (dirty)
		munmap(dirty, sb.map_blocks);
	map = NULL;
	dirty = NULL;
}

/* errno, said briefly (strerror's table is 3 KB) */
static int sys_err(void)
{
	return err(errno == ENOENT ? "it isn't there" : errno == ENOSPC ? "there's no room for it" :
		   errno == EACCES || errno == EROFS ? "it can't be changed" :
		   errno == EEXIST ? "it's already there" : errno == ENOMEM ? "no memory" :
		   "it couldn't be done");
}

/* ---- output, without stdio ---- */

static void put(int fd, const char *s) { write(fd, s, strlen(s)); }

static char *num(char *p, unsigned long n)
{
	char t[12];
	int k = 0;

	do
		t[k++] = '0' + n % 10;
	while (n /= 10);
	while (k)
		*p++ = t[--k];
	*p = 0;
	return p;
}

/* an answer line: fields joined by tabs */
static void say(const char *a, const char *b, const char *c, const char *d)
{
	char l[200];
	const char *f[4] = { a, b, c, d };
	int i;

	l[0] = 0;
	for (i = 0; i < 4 && f[i]; i++) {
		if (i)
			strcat(l, "\t");
		strncat(l, f[i], sizeof(l) - strlen(l) - 3);
	}
	strcat(l, "\n");
	put(1, l);
}

static int err(const char *w)
{
	strncpy(why, w, sizeof(why) - 1);
	return -1;
}

/* ---- the device ---- */

/* (pread and pwrite: one system call a block, not two -- each is ~1 ms) */
static int bread(u16 b, void *p)
{
	if (pread(dev, p, BS, (off_t)b * BS) != BS)
		return err("the " DISK " couldn't be read");
	return 0;
}

static int bwrite(u16 b, const void *p)
{
	if (pwrite(dev, p, BS, (off_t)b * BS) != BS)
		return err("the " DISK " couldn't be written");
	return 0;
}

/*
 * A file's data moves in runs: its blocks are mostly one after another
 * (alloc takes the next free one), and a run of them is one read or write
 * of up to RUN blocks -- a block at a time, each with its system calls
 * (and the RAM disk's write), was three times the disk's own time. The
 * buffer is mapped only while a file is copied (pfs -s stays small).
 */
#define RUN	8
static u8 *run_buf;
static int run_max;			/* blocks it holds: RUN, or 1 (io) */

static void run_get(void)
{
	void *p = mmap(NULL, RUN * BS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (p == MAP_FAILED) {
		run_buf = io;
		run_max = 1;
	} else {
		run_buf = p;
		run_max = RUN;
	}
}

static void run_put(void)
{
	if (run_buf && run_buf != io)
		munmap(run_buf, RUN * BS);
	run_buf = NULL;
}

/* n blocks from b on, from or to p */
static int brun(u16 b, void *p, int n, int write)
{
	ssize_t r = write ? pwrite(dev, p, n * BS, (off_t)b * BS) : pread(dev, p, n * BS, (off_t)b * BS);

	if (r != n * BS)
		return err(write ? "the " DISK " couldn't be written" : "the " DISK " couldn't be read");
	return 0;
}

static int sb_write(void)
{
	memset(io, 0, BS);
	memcpy(io, &sb, sizeof(sb));
	return bwrite(0, io);
}

/* the map's changed blocks out, then the superblock (gen counted) */
static int sync_map(void)
{
	int i, any = 0;

	for (i = 0; i < sb.map_blocks; i++)
		if (dirty[i]) {
			if (bwrite(1 + i, (u8 *)map + i * BS) < 0)
				return -1;
			dirty[i] = 0;
			any = 1;
		}
	if (!any)
		return 0;
	sb.gen++;
	return sb_write();
}

static void set(u16 b, u16 v)
{
	map[b] = v;
	dirty[b * 2 / BS] = 1;
}

static u16 alloc(void)
{
	u32 i, b;

	for (i = 0; i < sb.nblocks; i++) {
		b = (hint + i) % sb.nblocks;
		if (!map[b]) {
			set(b, END);
			hint = b + 1;
			return b;
		}
	}
	err("the " DISK " is full");
	return 0;
}

static void free_chain(u16 b)
{
	while (b && b != END && b != RSV && b < sb.nblocks) {
		u16 n = map[b];

		set(b, 0);
		b = n;
	}
}

static u32 nfree(void)
{
	u32 i, n = 0;

	for (i = 0; i < sb.nblocks; i++)
		n += !map[i];
	return n;
}

#ifdef AMIGA
static int new_disk(void), load(int may_format);
#endif

/* an empty filesystem, named name */
static int format(const char *name)
{
	u32 i, mb, gen = sb.gen;

#ifdef AMIGA
	if (new_disk() < 0)
		return -1;
#endif
	map_free();
	memset(&sb, 0, sizeof(sb));
	memcpy(sb.magic, MAGIC, 8);
	sb.nblocks = lseek(dev, 0, SEEK_END) / BS;
	if (sb.nblocks > 65000)
		sb.nblocks = 65000;
	if (sb.nblocks < 64)
		return err("the " DISK " is too small");
	mb = (sb.nblocks * 2 + BS - 1) / BS;
	sb.map_blocks = mb;
	sb.root = 1 + mb;
	strncpy(sb.name, name, sizeof(sb.name) - 1);
	sb.map_blocks = mb;
	map = get(mb * BS);
	dirty = get(mb);
	if (!map || !dirty)
		return err("no memory");
	for (i = 0; i <= mb; i++)
		set(i, RSV);
	set(sb.root, END);
	memset(blk, 0, BS);
	if (bwrite(sb.root, blk) < 0)
		return -1;
	sb.gen = gen + 1000;	/* (the other pfs reads it all again) */
#ifdef AMIGA
	if (sync_map() < 0 || fsync(dev) < 0)
		return err("the disk can't be written");
	close(dev);		/* (no longer new) */
	dev = -1;
	map_free();
	return load(0);
#else
	return sync_map();
#endif
}

#ifdef AMIGA
static int locked, ours;	/* (ours: the disk the system started from) */

/* the disk with our files on it, opened; else -1 */
static int find_disk(void)
{
	int i;

	if (dev >= 0)
		close(dev);
	dev = -1;
	map_free();
	ours = 0;
	for (i = 0; i < NDEVS && devs[i]; i++) {
		locked = 0;
		if ((dev = open(devs[i], O_RDWR)) < 0 && errno == EROFS) {
			locked = 1;
			dev = open(devs[i], O_RDONLY);
		}
		if (dev < 0)
			continue;
		if (bread(0, io) == 0) {
			if (!memcmp(io, MAGIC, 8))
				return 0;
			if (!memcmp(io + BS - 8, "NUGBOOT", 8))
				ours = 1;
		}
		close(dev);
		dev = -1;
	}
	return -1;
}

/* a disk to format: one that isn't the system's, opened as new (blank ones
 * can't be read) */
static int new_disk(void)
{
	static const u16 look[3] = { 1, 880, 1759 };
	int i, k, fd, quick = 1;
	u16 b;

	find_disk();
	if (dev >= 0)
		close(dev);
	dev = -1;
	map_free();
	for (i = 0; i < NDEVS && devs[i]; i++) {
		int hd = !strcmp(devs[i], "/dev/hd0");

		if ((fd = open(devs[i], O_RDONLY)) < 0)
			continue;
		if (pread(fd, io, BS, 0) == BS && !memcmp(io + BS - 8, "NUGBOOT", 8)) {
			close(fd);
			continue;
		}
		if (hd && i && !memcmp(io, MAGIC, 8)) {
			/* (a floppy was meant, likely: not without its name) */
			close(fd);
			return err("the hard disk has files: PFS=/dev/hd0 pfs format");
		}
		for (k = 0; k < 3 && !hd; k++)	/* (it has tracks already, or is it blank?) */
			if (pread(fd, io, BS, (off_t)look[k] * BS) != BS)
				quick = 0;
		close(fd);
		if ((dev = open(devs[i], O_RDWR | O_TRUNC)) >= 0) {
			memset(io, 0, BS);
			for (b = 0; b < 1760 && !quick; b++)
				if (bwrite(b, io) < 0)
					return -1;
			return 0;
		}
		return err(errno == EROFS ? "the disk is locked" : "the disk can't be written");
	}
	return err("there's no disk to initialize");
}
#endif

/* the superblock, and the map if it's changed (or not read yet) */
static int load(int may_format)
{
	struct sb s;
	u32 i;

#ifdef AMIGA
	if ((may_format || dev < 0) && find_disk() < 0)
		return err("there's no disk with files");
	may_format = 0;
#else
	if (dev < 0 && (dev = open(DEV, O_RDWR)) < 0)
		return err("there's no " DISK);
#endif
	if (bread(0, io) < 0)
		return -1;
	memcpy(&s, io, sizeof(s));
	if (memcmp(s.magic, MAGIC, 8)) {
		if (!may_format)
			return err("the " DISK " has no files yet");
		return format(DISK);
	}
	if (map && s.gen == sb.gen && s.nblocks == sb.nblocks)
		return 0;
	map_free();
	sb = s;
	map = get(sb.map_blocks * BS);
	dirty = get(sb.map_blocks);
	if (!map || !dirty)
		return err("no memory");
	for (i = 0; i < sb.map_blocks; i++)
		if (bread(1 + i, (u8 *)map + i * BS) < 0) {
			map_free();
			return -1;
		}
	return 0;
}

static int pid_of(const char *p)
{
	int n = 0;

	while (*p >= '0' && *p <= '9')
		n = n * 10 + *p++ - '0';
	return n;
}

/* taken in turns with the other pfs (the desktop's, the shell's) */
static int lock(void)
{
	char p[12];
	int fd, n, tries = 0;

	for (;;) {
		fd = open(LOCK, O_WRONLY | O_CREAT | O_EXCL, 0644);
		if (fd >= 0) {
			n = num(p, getpid()) - p;
			write(fd, p, n);
			close(fd);
			return 0;
		}
		if (errno != EEXIST)
			return 0;		/* (no /tmp: alone, then) */
		fd = open(LOCK, O_RDONLY);
		n = fd >= 0 ? read(fd, p, sizeof(p) - 1) : 0;
		if (fd >= 0)
			close(fd);
		p[n > 0 ? n : 0] = 0;
		if (n <= 0 || (kill(pid_of(p), 0) < 0 && errno == ESRCH))
			unlink(LOCK);		/* (its owner's gone) */
		else if (++tries > 600)
			return err("the " DISK " is busy");
		else
			usleep(50000);
	}
}

static void unlock(void) { unlink(LOCK); }

/* ---- folders ---- */

/* the entry named name in folder dir (name NULL: a free slot, the folder
 * made longer if it must be) */
static int find(u16 dir, const char *name, struct at *a)
{
	u16 b = dir, last = dir;
	int i;

	while (b && b != END && b < sb.nblocks) {
		if (bread(b, blk) < 0)
			return -1;
		for (i = 0; i < EPB; i++) {
			struct ent *e = (struct ent *)blk + i;

			if (name ? e->name[0] && !strcmp(e->name, name) : !e->name[0]) {
				a->blk = b;
				a->slot = i;
				a->dir = dir;
				a->e = *e;
				return 0;
			}
		}
		last = b;
		b = map[b];
	}
	if (name)
		return err("it isn't there");
	if (!(b = alloc()))
		return -1;
	set(last, b);
	memset(blk, 0, BS);
	if (bwrite(b, blk) < 0)
		return -1;
	a->blk = b;
	a->slot = 0;
	a->dir = dir;
	memset(&a->e, 0, sizeof(a->e));
	return 0;
}

static int put_ent(struct at *a)
{
	if (bread(a->blk, blk) < 0)
		return -1;
	((struct ent *)blk)[a->slot] = a->e;
	return bwrite(a->blk, blk);
}

/* a path, "Vol:a:b" (the desktop's: the volume's name first) or "a/b" (the
 * shell's), to where it is; the top folder: blk 0, e.kind 'd', e.first root */
static int walk(const char *path, struct at *a)
{
	char n[48];
	const char *p = path, *c;
	u16 dir = sb.root;
	int k;

	if ((c = strchr(p, ':')))
		p = c + 1;
	memset(a, 0, sizeof(*a));
	a->e.kind = 'd';
	a->e.first = sb.root;
	for (;;) {
		while (*p == ':' || *p == '/')
			p++;
		if (!*p)
			return 0;
		for (k = 0; *p && *p != ':' && *p != '/'; p++)
			if (k < (int)sizeof(n) - 1)
				n[k++] = *p;
		n[k] = 0;
		if (a->blk && a->e.kind != 'd')
			return err("it isn't there");
		if (a->blk)
			dir = a->e.first;
		if (find(dir, n, a) < 0)
			return -1;
	}
}

/* the folder a path's in, and its last name */
static int parent(const char *path, struct at *d, char *name)
{
	char t[200];
	char *s;
	int l = strlen(path);

	if (l >= (int)sizeof(t))
		return err("the name is too long");
	strcpy(t, path);
	while (l && (t[l - 1] == ':' || t[l - 1] == '/'))
		t[--l] = 0;
	s = t + l;
	while (s > t && s[-1] != ':' && s[-1] != '/')
		s--;
	if (!*s || strlen(s) > 31)
		return err(*s ? "the name is too long" : "it needs a name");
	strcpy(name, s);
	*s = 0;
	if (!strchr(path, ':') && !strchr(path, '/'))
		t[0] = 0;
	if (walk(t, d) < 0)
		return -1;
	if (d->e.kind != 'd')
		return err("that's not a folder");
	return 0;
}

/* a new entry, name in the folder at d */
static int create(struct at *d, const char *name, struct at *a, int kind)
{
	struct at x;

	if (!find(d->e.first, name, &x))
		return err("it's already there");
	if (find(d->e.first, NULL, a) < 0)
		return -1;
	memset(&a->e, 0, sizeof(a->e));
	strcpy(a->e.name, name);
	a->e.kind = kind;
	a->e.mode = 0644;
	if (kind == 'd') {
		if (!(a->e.first = alloc()))
			return -1;
		memset(blk, 0, BS);
		if (bwrite(a->e.first, blk) < 0)
			return -1;
	}
	return 0;
}

static int remove_tree(struct ent *e);

/* a folder's contents deleted */
static int empty_dir(u16 dir)
{
	u16 b = dir;
	int i;

	while (b && b != END && b < sb.nblocks) {
		u8 save[BS];

		if (bread(b, save) < 0)
			return -1;
		for (i = 0; i < EPB; i++) {
			struct ent *e = (struct ent *)save + i;

			if (e->name[0] && remove_tree(e) < 0)
				return -1;
		}
		b = map[b];
	}
	return 0;
}

static int remove_tree(struct ent *e)
{
	if (e->kind == 'd' && empty_dir(e->first) < 0)
		return -1;
	free_chain(e->first);
	return 0;
}

static int delete(const char *path)
{
	struct at a;

	if (walk(path, &a) < 0)
		return -1;
	if (!a.blk)
		return err("the top folder can't be deleted");
	if (remove_tree(&a.e) < 0)
		return -1;
	a.e.name[0] = 0;
	if (put_ent(&a) < 0)
		return -1;
	return sync_map();
}

/* ---- copies ---- */

static int is_unix(const char *loc) { return loc[0] != '@'; }

static const char *pf_path(const char *loc) { return loc[0] == '@' ? loc + 2 : loc; }

static int text_kind(const char *name, const u8 *p, int n)
{
	const char *dot = strrchr(name, '.');
	int i;

	if (dot && (!strcmp(dot, ".txt") || !strcmp(dot, ".c") || !strcmp(dot, ".h") ||
		    !strcmp(dot, ".sh") || !strcmp(dot, ".md")))
		return 1;
	for (i = 0; i < n; i++)
		if (!p[i])
			return 0;
	return 1;
}

/* the Unix file at from, in as name in the folder at d */
static int file_in(const char *from, struct at *d, const char *name, int mode)
{
	struct at a;
	u16 prev = 0, b;
	int fd, n, first = 1;

	if ((fd = open(from, O_RDONLY)) < 0)
		return sys_err();
	if (create(d, name, &a, 'f') < 0) {
		close(fd);
		return -1;
	}
	a.e.mode = mode & 0777;
	a.e.kind = mode & 0111 ? 'a' : 't';
	run_get();
	for (;;) {
		int want = run_max * BS, k, i, done, m;
		u16 bl[RUN];

		for (n = 0; n < want; n += m) {	/* (a short read: more, to fill it) */
			m = read(fd, run_buf + n, want - n);
			if (m < 0) {
				sys_err();
				goto fail;
			}
			if (!m)
				break;
		}
		if (!n)
			break;
		if (first && a.e.kind == 't' && !text_kind(name, run_buf, n < BS ? n : BS))
			a.e.kind = 'f';
		first = 0;
		k = (n + BS - 1) / BS;
		memset(run_buf + n, 0, k * BS - n);
		for (i = 0; i < k; i++) {
			if (!(b = alloc()))
				goto fail;
			if (prev)
				set(prev, b);
			else
				a.e.first = b;
			prev = b;
			bl[i] = b;
		}
		/* (written in runs of blocks one after another) */
		for (i = 0; i < k; i += done) {
			for (done = 1; i + done < k && bl[i + done] == bl[i] + done; done++)
				;
			if (brun(bl[i], run_buf + i * BS, done, 1) < 0)
				goto fail;
		}
		a.e.size += n;
		if (n < want)
			break;
	}
	run_put();
	close(fd);
	if (sync_map() < 0)
		return -1;
	return put_ent(&a);
fail:
	run_put();
	close(fd);
	free_chain(a.e.first);
	sync_map();
	return -1;
}

static int copy_in(const char *from, struct at *d, const char *name);

/* a folder's names, without opendir (its malloc brings stdio) */
struct d64 {
	unsigned long long ino;
	long long off;
	unsigned short reclen;
	unsigned char type;
	char name[];
};

static int dir_in(const char *from, struct at *d, const char *name)
{
	struct at a;
	char f[256], dbuf[256];
	int fd, n, i, r = 0;

	if (create(d, name, &a, 'd') < 0)
		return -1;
	if (sync_map() < 0 || put_ent(&a) < 0)
		return -1;
	if ((fd = open(from, O_RDONLY | O_DIRECTORY)) < 0)
		return sys_err();
	while (!r && (n = syscall(SYS_getdents64, fd, dbuf, sizeof(dbuf))) > 0)
		for (i = 0; !r && i < n; i += ((struct d64 *)(dbuf + i))->reclen) {
			const char *nm = ((struct d64 *)(dbuf + i))->name;

			if (!strcmp(nm, ".") || !strcmp(nm, "..") ||
			    strlen(from) + strlen(nm) + 2 > sizeof(f))
				continue;
			strcpy(f, from);
			strcat(f, "/");
			strcat(f, nm);
			r = copy_in(f, &a, nm);
		}
	close(fd);
	return r;
}

static int copy_in(const char *from, struct at *d, const char *name)
{
	struct stat st;

	if (stat(from, &st) < 0)
		return sys_err();
	if (strlen(name) > 31)
		return err("the name is too long");
	if (S_ISDIR(st.st_mode))
		return dir_in(from, d, name);
	if (!S_ISREG(st.st_mode))
		return 0;			/* (devices, sockets: not copied) */
	return file_in(from, d, name, st.st_mode);
}

static int copy_out(struct ent *e, const char *to)
{
	if (e->kind == 'd') {
		u16 b = e->first;
		int i;

		if (mkdir(to, 0755) < 0 && errno != EEXIST)
			return sys_err();
		while (b && b != END && b < sb.nblocks) {
			u8 save[BS];

			if (bread(b, save) < 0)
				return -1;
			for (i = 0; i < EPB; i++) {
				struct ent *c = (struct ent *)save + i;
				char t[256];

				if (!c->name[0] || strlen(to) + strlen(c->name) + 2 > sizeof(t))
					continue;
				strcpy(t, to);
				strcat(t, "/");
				strcat(t, c->name);
				if (copy_out(c, t) < 0)
					return -1;
			}
			b = map[b];
		}
		return 0;
	} else {
		u32 left = e->size;
		u16 b = e->first;
		int fd = open(to, O_WRONLY | O_CREAT | O_TRUNC, e->mode ? e->mode : 0644);

		if (fd < 0)
			return sys_err();
		/* its full size first: ramfs (no MMU) keeps it in one piece then,
		 * and a program runs from it in place (a failure: written as it
		 * comes) */
		if (left)
			ftruncate(fd, left);
		run_get();
		while (left && b && b != END && b < sb.nblocks) {
			u16 first = b;
			int k = 1, n;

			/* (the run: blocks one after another, up to what's left) */
			while (k < run_max && (u32)k * BS < left && map[b] == b + 1) {
				b = map[b];
				k++;
			}
			n = (u32)k * BS < left ? k * BS : (int)left;
			if (brun(first, run_buf, k, 0) < 0) {
				run_put();
				close(fd);
				return -1;
			}
			if (write(fd, run_buf, n) != n) {
				sys_err();
				run_put();
				close(fd);
				return -1;
			}
			left -= n;
			b = map[b];
		}
		run_put();
		close(fd);
		if (left)
			return err("the file is damaged");
		return 0;
	}
}

/* c FROM TO: one end the ProFile, the other Unix */
static int copy(const char *from, const char *to)
{
	struct at a, d;
	char name[48];

	if (is_unix(from) && !is_unix(to)) {
		if (parent(pf_path(to), &d, name) < 0)
			return -1;
		if (!walk(pf_path(to), &a) && (delete(pf_path(to)) < 0 ||
					       parent(pf_path(to), &d, name) < 0))
			return -1;
		return copy_in(from, &d, name);
	}
	if (!is_unix(from) && is_unix(to)) {
		if (walk(pf_path(from), &a) < 0)
			return -1;
		return copy_out(&a.e, to);
	}
	return err("a copy goes to or from the " DISK);
}

/* r LOC NEW: renamed, or moved to another folder */
static int move(const char *from, const char *to)
{
	struct at a, d, n;
	char name[48];

	if (walk(pf_path(from), &a) < 0)
		return -1;
	if (!a.blk)
		return err("the top folder can't be moved");
	if (parent(pf_path(to), &d, name) < 0)
		return -1;
	if (a.e.kind == 'd') {		/* (not into itself) */
		struct at t;
		char p[200];
		char *s;

		strncpy(p, pf_path(to), sizeof(p) - 1);
		p[sizeof(p) - 1] = 0;
		while ((s = strrchr(p, ':')) || (s = strrchr(p, '/'))) {
			*s = 0;
			if (!walk(p, &t) && t.blk && t.e.first == a.e.first)
				return err("a folder can't go inside itself");
		}
	}
	if (create(&d, name, &n, a.e.kind == 'd' ? 'f' : a.e.kind) < 0)
		return -1;
	n.e = a.e;
	memset(n.e.name, 0, sizeof(n.e.name));
	strcpy(n.e.name, name);
	if (sync_map() < 0 || put_ent(&n) < 0)
		return -1;
	a.e.name[0] = 0;
	return put_ent(&a);
}

/* ---- the desktop's requests ---- */

static void list(const char *loc)
{
	struct at a;
	u16 b;
	int i;

	if (walk(pf_path(loc), &a) < 0 || (a.e.kind != 'd' && err("that's not a folder"))) {
		say("l", "err", why, NULL);
		return;
	}
	for (b = a.e.first; b && b != END && b < sb.nblocks; b = map[b]) {
		if (bread(b, blk) < 0) {
			say("l", "err", why, NULL);
			return;
		}
		for (i = 0; i < EPB; i++) {
			struct ent *e = (struct ent *)blk + i;
			char k[2] = { e->kind, 0 }, s[12], l[100];

			if (!e->name[0])
				continue;
			num(s, e->size);
			l[0] = 0;
			strcat(l, "e\t");
			strcat(l, k);
			strcat(l, "\t-\t-\t");
			strcat(l, s);
			strcat(l, "\t");
			strcat(l, e->name);
			strcat(l, "\n");
			put(1, l);
		}
	}
	say("l", "ok", NULL, NULL);
}

static void answer(char c, int r)
{
	char k[2] = { c, 0 };

	if (r < 0)
		say(k, "err", why[0] ? why : "it couldn't be done", NULL);
	else
		say(k, "ok", NULL, NULL);
}

static void request(char *line)
{
	char *f[4] = { 0 }, *p = line;
	char k[2];
	int n = 0;
	struct at a;

	while (n < 4) {
		f[n++] = p;
		if (!(p = strchr(p, '\t')))
			break;
		*p++ = 0;
	}
	why[0] = 0;
	k[0] = f[0][0];
	k[1] = 0;
	if (lock() < 0) {
		say(k, "err", why, NULL);
		return;
	}
	if (load(f[0][0] == 'm') < 0 && f[0][0] != 'v') {
#ifdef AMIGA
		if (f[0][0] == 'm' && ours)
			say("m", "nug", NULL, NULL);
		else
#endif
		if (f[0][0] == 'm')
			say("m", "bad", why, NULL);
		else
			say(k, "err", why, NULL);
		unlock();
		return;
	}
	switch (f[0][0]) {
	case 'm':
#ifdef AMIGA
		say("m", "ok", sb.name, locked ? "1" : "0");
#else
		say("m", "ok", sb.name, "0");
#endif
		break;
	case 'u': case 'f': case 'j':
		answer(k[0], sync_map());
		break;
	case 'l':
		list(f[1] ? f[1] : "");
		break;
	case 'c':
		answer('c', f[2] ? copy(f[1], f[2]) : err("what to"));
		break;
	case 'x':
		answer('x', f[1] ? delete(pf_path(f[1])) : -1);
		break;
	case 'k': {
		struct at d;
		char name[48];

		answer('k', !f[1] || parent(pf_path(f[1]), &d, name) < 0 ||
			    create(&d, name, &a, 'd') < 0 || sync_map() < 0 ? -1 : put_ent(&a));
		break;
	}
	case 'r':
		answer('r', f[2] ? move(f[1], f[2]) : -1);
		break;
	case 's':
		say("s", f[1] && !walk(pf_path(f[1]), &a) ? (a.e.kind == 'd' ? "d" : "f") : "-",
		    NULL, NULL);
		break;
	case 'v':
		answer('v', format(f[2] && f[2][0] ? f[2] : DISK));
		break;
	case 'n':			/* n NAME: the ProFile's own name (the desktop's) */
		if (!f[1] || !f[1][0] || strlen(f[1]) > 27 || strchr(f[1], ':')) {
			say("n", "err", "that name won't do", NULL);
			break;
		}
		memset(sb.name, 0, sizeof(sb.name));
		strcpy(sb.name, f[1]);
		sb.gen++;
		answer('n', sb_write());
		break;
	default:
		say(k, "err", "what?", NULL);
	}
	unlock();
}

static void serve(void)
{
	static char line[512];
	int n = 0;
	char c;

	while (read(0, &c, 1) == 1) {
		if (c != '\n') {
			if (n < (int)sizeof(line) - 1)
				line[n++] = c;
			continue;
		}
		line[n] = 0;
		n = 0;
		if (line[0])
			request(line);
	}
}

/* ---- the shell's ---- */

static int usage(void)
{
	put(2, "usage: pfs ls [DIR] | get FILE [TO] | put FROM [TO] | rm FILE |\n"
	       "       mkdir DIR | mv FILE NEW | df | format\n"
	       "(files on the " DISK ": paths from its top, as notes/todo.txt)\n");
	return 1;
}

static int fail(void)
{
	put(2, "pfs: ");
	put(2, why[0] ? why : "it couldn't be done");
	put(2, "\n");
	unlock();
	return 1;
}

static const char *base(const char *p)
{
	const char *s = p + strlen(p);

	while (s > p && (s[-1] == '/'))
		s--;
	while (s > p && s[-1] != '/')
		s--;
	return s;
}

int main(int argc, char **argv)
{
	const char *cmd = argc > 1 ? argv[1] : "";
	struct at a, d;
	char name[48], t[256], s[12];
#ifdef AMIGA
	{
		const char *e = getenv("PFS");

		if (e && *e)
			devs[0] = e, devs[1] = NULL;
	}
#endif

	if (!strcmp(cmd, "-s")) {
		serve();
		return 0;
	}
	if (!cmd[0] || !strcmp(cmd, "-h") || !strcmp(cmd, "--help"))
		return usage();
	/* a change: the desktop's kept copies of the ProFile's apps (nugdesk's
	 * pfc) may be out of date -- it looks at this file's time before it
	 * runs one (touched first: a change that fails halfway counts too) */
	if (!strcmp(cmd, "put") || !strcmp(cmd, "rm") || !strcmp(cmd, "mv") ||
	    !strcmp(cmd, "mkdir") || !strcmp(cmd, "format")) {
		int fd = open("/tmp/.pfs-changed", O_WRONLY | O_CREAT | O_TRUNC, 0644);

		if (fd >= 0) {
			write(fd, "", 0);
			close(fd);
		}
	}
	if (lock() < 0 || load(!strcmp(cmd, "format")) < 0) {
		if (strcmp(cmd, "format"))
			return fail();
	}
	if (!strcmp(cmd, "ls")) {
		u16 b;
		int i;

		if (walk(argc > 2 ? argv[2] : "", &a) < 0)
			return fail();
		if (a.e.kind != 'd') {
			put(1, a.e.name);
			put(1, "\n");
		} else
			for (b = a.e.first; b && b != END && b < sb.nblocks; b = map[b]) {
				if (bread(b, blk) < 0)
					return fail();
				for (i = 0; i < EPB; i++) {
					struct ent *e = (struct ent *)blk + i;
					char l[80];
					int k;

					if (!e->name[0])
						continue;
					num(s, e->size);
					for (k = 0; k < 9 - (int)strlen(s); k++)
						l[k] = ' ';
					l[k] = 0;
					put(1, e->kind == 'd' ? "    <dir>" : l);
					if (e->kind != 'd')
						put(1, s);
					put(1, "  ");
					put(1, e->name);
					put(1, e->kind == 'd' ? "/\n" : "\n");
				}
			}
	} else if (!strcmp(cmd, "get") && argc > 2) {
		const char *to = argc > 3 ? argv[3] : base(argv[2]);
		struct stat st;

		if (walk(argv[2], &a) < 0)
			return fail();
		if (!a.blk)
			strcpy(a.e.name, sb.name);
		if (!stat(to, &st) && S_ISDIR(st.st_mode) && strlen(to) + strlen(a.e.name) + 2 < sizeof(t)) {
			strcpy(t, to);
			strcat(t, "/");
			strcat(t, a.e.name);
			to = t;
		}
		if (copy_out(&a.e, to) < 0)
			return fail();
	} else if (!strcmp(cmd, "put") && argc > 2) {
		const char *to = argc > 3 ? argv[3] : "";

		/* TO a folder there: in it, under its own name */
		if (!walk(to, &a) && a.e.kind == 'd') {
			if (strlen(to) + strlen(base(argv[2])) + 2 > sizeof(t))
				return usage();
			strcpy(t, to);
			if (t[0] && t[strlen(t) - 1] != '/')
				strcat(t, "/");
			strcat(t, base(argv[2]));
			to = t;
		}
		if ((!walk(to, &a) && delete(to) < 0) || parent(to, &d, name) < 0 ||
		    copy_in(argv[2], &d, name) < 0)
			return fail();
	} else if (!strcmp(cmd, "rm") && argc > 2) {
		if (delete(argv[2]) < 0)
			return fail();
	} else if (!strcmp(cmd, "mkdir") && argc > 2) {
		if (parent(argv[2], &d, name) < 0 || create(&d, name, &a, 'd') < 0 ||
		    sync_map() < 0 || put_ent(&a) < 0)
			return fail();
	} else if (!strcmp(cmd, "mv") && argc > 3) {
		if (move(argv[2], argv[3]) < 0)
			return fail();
	} else if (!strcmp(cmd, "df")) {
		u32 fr = nfree();

		put(1, sb.name);
		put(1, ": ");
		num(s, (sb.nblocks - fr) / 2);
		put(1, s);
		put(1, " KB used, ");
		num(s, fr / 2);
		put(1, s);
		put(1, " KB free\n");
	} else if (!strcmp(cmd, "format")) {
#ifndef AMIGA
		if (dev < 0 && (dev = open(DEV, O_RDWR)) < 0)
			return err("there's no " DISK), fail();
#endif
		if (format(DISK) < 0)
			return fail();
	} else {
		unlock();
		return usage();
	}
	unlock();
	return 0;
}
