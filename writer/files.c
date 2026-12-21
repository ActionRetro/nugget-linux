/*
 * NugWrite's files: on a Unix folder (the 68030 Macs' disks, the RAM
 * disk), read and written in place; on a Mac disk (the Plus's floppies,
 * the Lisa's ProFile), through the desktop's disk helper (nug_disk:
 * copied to the RAM disk and read there; written there and copied over).
 */
#include "app.h"
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/syscall.h>

int rename(const char *from, const char *to);	/* (stdio.h's, without the rest) */

struct place cur_place;
static char ans[260];

static void got(const char *line, void *ctx) { (void)ctx; strncpy(ans, line, sizeof(ans) - 1); }
static int ans_ok(void) { return !strncmp(ans + 1, "\tok", 3); }

void place_name(struct place *pl, char *out, int max)
{
	char t[200];
	int l;

	if (pl->mac) {
		strcpy(t, pl->vol);
		strcat(t, ":");
		strncat(t, pl->dir, sizeof(t) - strlen(t) - 1);
	} else
		strcpy(t, pl->dir[0] ? pl->dir : "/");
	l = strlen(t);
	if (l >= max) {			/* (its end) */
		memcpy(out, "...", 3);
		memcpy(out + 3, t + l - max + 4, max - 4);
		out[max - 1] = 0;
	} else
		strcpy(out, t);
}

static int mac_disk(const char *drive, char *vol)
{
	char req[8] = "n\t";
	int i, k;

	strcat(req, drive);
	ans[0] = 0;
	if (nug_disk(req, got, NULL) < 0 || !ans_ok())
		return 0;
	for (i = 0, k = 0; ans[i] && k < 2; i++)
		k += ans[i] == '\t';
	for (k = 0; ans[i] && ans[i] != '\t' && k < 31; i++)
		vol[k++] = ans[i];
	vol[k] = 0;
	return k > 0;
}

int places(struct place *out, int max)
{
	int n = 0;
	const char *home = getenv("HOME");

	memset(out, 0, sizeof(*out) * max);
#ifdef SE30
	if (home && home[0] && strcmp(home, "/")) {
		strncpy(out[n].dir, home, sizeof(out[n].dir) - 1);
		n++;
	}
	if (!access("/hd", F_OK) && n < max)
		strcpy(out[n++].dir, "/hd");
	if (n < max)
		strcpy(out[n++].dir, "/");
	if (n < max)
		strcpy(out[n++].dir, "/tmp");
#else
	(void)home;
	{
		static const char *const dr[2] = { "@0", "@1" };
		int i;

		for (i = 0; i < 2 && n < max - 1; i++)
			if (mac_disk(dr[i], out[n].vol)) {
				out[n].mac = 1;
				strcpy(out[n].drive, dr[i]);
				n++;
				if (lisa)
					break;		/* (the Lisa: its ProFile alone) */
			}
	}
	strcpy(out[n++].dir, "/tmp");		/* (the RAM disk) */
#endif
	return n;
}

static int ext_ok(const char *n)
{
	const char *d = strrchr(n, '.');
	int i;

	if (!d)
		return 0;
	for (i = 0; i < FMT_N; i++)
		if (!nw_strncasecmp(d + 1, fmt_ext[i], 5) && strlen(d + 1) == strlen(fmt_ext[i]))
			return 1;
	return !nw_strncasecmp(d + 1, "htm", 4) || !nw_strncasecmp(d + 1, "text", 5);
}

static int nent, maxent;
static struct fentry *ents;

static void add(const char *n, int dir, int any)
{
	int i, j;

	if (nent == maxent || strlen(n) > 39 || n[0] == '.')
		return;
	if (!dir && !any && !ext_ok(n))
		return;
	for (i = 0; i < nent && (ents[i].dir > dir || (ents[i].dir == dir &&
						     nw_strncasecmp(ents[i].name, n, 40) < 0)); i++)
		;
	for (j = nent; j > i; j--)
		ents[j] = ents[j - 1];
	strcpy(ents[i].name, n);
	ents[i].dir = dir;
	nent++;
}

static void listed(const char *line, void *ctx)
{
	int i, k;

	(void)ctx;
	if (line[0] != 'e' || line[1] != '\t')
		return;
	for (i = 0, k = 0; line[i] && k < 5; i++)	/* (its sixth field: the name) */
		k += line[i] == '\t';
	/* (a Mac document of any name: Word's and the rest are typed, not named) */
	add(line + i, line[2] == 'd', !strncmp(line + 4, "WDBN", 4) || !strncmp(line + 4, "TEXT", 4) ||
	    !strncmp(line + 4, "W8BN", 4) || !strncmp(line + 4, "RTF ", 4));
}

int list_place(struct place *pl, struct fentry *out, int max)
{
	ents = out, maxent = max, nent = 0;
	if (pl->mac) {
		char req[220] = "l\t";

		strcat(req, pl->drive);
		strcat(req, pl->vol);
		strcat(req, ":");
		strcat(req, pl->dir);
		nug_disk(req, listed, NULL);
	} else {
		static char b[1024];
		int fd = open(pl->dir[0] ? pl->dir : "/", O_RDONLY | O_DIRECTORY), n, i;

		while (fd >= 0 && (n = syscall(SYS_getdents64, fd, b, sizeof(b))) > 0)
			for (i = 0; i < n; ) {
				unsigned short rl = *(unsigned short *)(b + i + 16);
				unsigned char type = b[i + 18];
				const char *nm = b + i + 19;

				if (type == 4)		/* DT_DIR */
					add(nm, 1, 0);
				else if (type == 8 || type == 0 || type == 10)
					add(nm, 0, 0);
				i += rl;
			}
		if (fd >= 0)
			close(fd);
	}
	return nent;
}

static void unix_path(struct place *pl, const char *name, char *out)
{
	strcpy(out, pl->dir[0] ? pl->dir : "");
	if (!out[0] || out[strlen(out) - 1] != '/')
		strcat(out, "/");
	strcat(out, name);
}

static void mac_path(struct place *pl, const char *name, char *out)
{
	strcpy(out, pl->drive);
	strcat(out, pl->vol);
	strcat(out, ":");
	strcat(out, pl->dir);
	strcat(out, name);
}

static int slurp(const char *path, u8 **data, unsigned *n)
{
	int fd = open(path, O_RDONLY), k;
	struct stat st;
	u8 *b;
	unsigned got_n = 0;

	if (fd < 0)
		return -1;
	if (fstat(fd, &st) < 0 || st.st_size > 16 * 1024 * 1024) {
		close(fd);
		return -1;
	}
	b = nw_alloc(st.st_size + 1);
	if (!b) {
		nug_room();			/* (the desktop let go of what it could) */
		b = nw_alloc(st.st_size + 1);
	}
	if (!b) {
		close(fd);
		return -2;
	}
	while (got_n < (unsigned)st.st_size && (k = read(fd, b + got_n, st.st_size - got_n)) > 0)
		got_n += k;
	close(fd);
	b[got_n] = 0;
	*data = b;
	*n = got_n;
	return 0;
}

int read_file(struct place *pl, const char *name, u8 **data, unsigned *n)
{
	char path[240];

	if (!pl->mac) {
		unix_path(pl, name, path);
		return slurp(path, data, n);
	}
	{
		char req[300] = "c\t", tmp[] = "/tmp/.nugwrite-in";
		int r;

		mac_path(pl, name, req + 2);
		strcat(req, "\t");
		strcat(req, tmp);
		ans[0] = 0;
		if (nug_disk(req, got, NULL) < 0 || !ans_ok())
			return -1;
		r = slurp(tmp, data, n);
		unlink(tmp);
		return r;
	}
}

static int spill(const char *path, const u8 *s, unsigned n)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644), ok = 1;

	if (fd < 0)
		return -1;
	while (n && ok) {
		int k = write(fd, s, n > 32768 ? 32768 : n);

		if (k <= 0)
			ok = 0;
		else
			s += k, n -= k;
	}
	if (close(fd) < 0)
		ok = 0;
	return ok ? 0 : -1;
}

int write_file(struct place *pl, const char *name, const u8 *data, unsigned n)
{
	char path[240];

	if (!pl->mac) {
		char tmp[250];

		/* (written beside it, then put in its place: a failed write
		 * leaves the old file whole) */
		unix_path(pl, name, path);
		strcpy(tmp, path);
		strcat(tmp, ".nw~");
		if (spill(tmp, data, n) < 0) {
			unlink(tmp);
			return -1;
		}
		if (rename(tmp, path) < 0) {
			unlink(tmp);
			return -1;
		}
		return 0;
	}
	{
		char req[300], tmp[48] = "/tmp/.nugwrite-out";
		const char *dot = strrchr(name, '.');
		int r;

		if (dot && strlen(dot) < 8)
			strcat(tmp, dot);	/* (its extension: the helper types it by that) */
		if (spill(tmp, data, n) < 0) {
			unlink(tmp);
			return -1;
		}
		strcpy(req, "x\t");
		mac_path(pl, name, req + 2);
		nug_disk(req, NULL, NULL);	/* (the old one out first) */
		strcpy(req, "c\t");
		strcat(req, tmp);
		strcat(req, "\t");
		mac_path(pl, name, req + strlen(req));
		ans[0] = 0;
		r = nug_disk(req, got, NULL) < 0 || !ans_ok() ? -1 : 0;
		{
			char f[8] = "f\t";

			strcat(f, pl->drive);
			nug_disk(f, NULL, NULL);
		}
		unlink(tmp);
		return r;
	}
}

static int open_in(struct place *pl, const char *name)
{
	u8 *data;
	unsigned n;
	const char *err;
	struct doc *d;
	int fmt, r = read_file(pl, name, &data, &n);

	if (r == -2) {
		alert("There isn't enough memory to open it.");
		return -1;
	}
	if (r < 0) {
		alert("It couldn't be read.");
		return -1;
	}
	fmt = fmt_guess(data, n, name);
	d = fmt_read(fmt, data, n, &err);
	nw_free(data);
	if (!d) {
		alert(err);
		return -1;
	}
	cur_place = *pl;
	load_doc(d, name, fmt);
	return 0;
}

int open_named(struct place *pl, const char *name)
{
	return open_in(pl, name);
}

int open_path(const char *arg)
{
	struct place pl;
	const char *s = strrchr(arg, ':'), *b = strrchr(arg, '/');

	memset(&pl, 0, sizeof(pl));
	if (s && arg[0] != '/') {		/* Volume:Folder:name, a Mac disk's */
		const char *c = strchr(arg, ':');
		struct place ps[4];
		int n = places(ps, 4), i;

		for (i = 0; i < n; i++)
			if (ps[i].mac && (int)strlen(ps[i].vol) == c - arg && !memcmp(ps[i].vol, arg, c - arg))
				break;
		if (i == n)
			return -1;
		pl = ps[i];
		if (s - c - 1 < (int)sizeof(pl.dir)) {
			memcpy(pl.dir, c + 1, s - c);
			pl.dir[s - c] = 0;
		}
		return open_in(&pl, s + 1);
	}
	if (b) {
		int l = b - arg;

		if (l >= (int)sizeof(pl.dir))
			return -1;
		memcpy(pl.dir, arg, l);
		pl.dir[l] = 0;
		if (!l)
			strcpy(pl.dir, "/");
		return open_in(&pl, b + 1);
	}
	strcpy(pl.dir, ".");
	return open_in(&pl, arg);
}

int save_doc(struct place *pl, const char *name, int fmt)
{
	struct buf b = { 0 };

	lay_doc(D);
	if (fmt_write(fmt, D, &b) < 0 || !b.n) {
		b_free(&b);
		alert(nw_oom ? "There isn't enough memory to save it." : "It couldn't be saved.");
		nw_oom = 0;
		return -1;
	}
	if (write_file(pl, name, b.p, b.n) < 0) {
		b_free(&b);
		alert("It couldn't be written (is the disk full, or locked?).");
		return -1;
	}
	b_free(&b);
	cur_place = *pl;
	strncpy(doc_name, name, sizeof(doc_name) - 1);
	doc_fmt = fmt;
	D->dirty = 0;
	title_now();
	draw_status();
	return 0;
}
