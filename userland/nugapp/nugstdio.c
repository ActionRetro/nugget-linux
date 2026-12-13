/*
 * nugstdio.c: nugstdio.h's formatter and files.
 */
#define NUGSTDIO_IMPL
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include "nugstdio.h"

/* (into buf, which has size bytes; n counts all, as C99's does) */
struct out { char *buf; size_t size, n; };

static void put(struct out *o, char c)
{
	if (o->n + 1 < o->size)
		o->buf[o->n] = c;
	o->n++;
}

static void pad(struct out *o, char c, int k)
{
	while (k-- > 0)
		put(o, c);
}

int nug_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
	struct out o = { buf, size, 0 };

	for (; *fmt; fmt++) {
		int left = 0, zero = 0, width = 0, prec = -1, lng = 0;
		char num[12], *s;
		unsigned long u;
		int len, neg = 0, base = 10;

		if (*fmt != '%') {
			put(&o, *fmt);
			continue;
		}
		fmt++;
		for (; *fmt == '-' || *fmt == '0'; fmt++)
			*fmt == '-' ? (left = 1) : (zero = 1);
		if (*fmt == '*') {
			width = va_arg(ap, int);
			fmt++;
		} else
			while (*fmt >= '0' && *fmt <= '9')
				width = width * 10 + *fmt++ - '0';
		if (*fmt == '.') {
			fmt++;
			prec = 0;
			if (*fmt == '*') {
				prec = va_arg(ap, int);
				fmt++;
			} else
				while (*fmt >= '0' && *fmt <= '9')
					prec = prec * 10 + *fmt++ - '0';
		}
		while (*fmt == 'l' || *fmt == 'z' || *fmt == 'h')
			lng |= *fmt++ != 'h';
		switch (*fmt) {
		case 's':
			s = va_arg(ap, char *);
			if (!s)
				s = "(null)";
			for (len = 0; s[len] && (prec < 0 || len < prec); len++)
				;
			if (!left)
				pad(&o, ' ', width - len);
			for (neg = 0; neg < len; neg++)
				put(&o, s[neg]);
			if (left)
				pad(&o, ' ', width - len);
			continue;
		case 'c':
			if (!left)
				pad(&o, ' ', width - 1);
			put(&o, (char)va_arg(ap, int));
			if (left)
				pad(&o, ' ', width - 1);
			continue;
		case '%':
			put(&o, '%');
			continue;
		case 'd':
		case 'i': {
			long v = lng ? va_arg(ap, long) : va_arg(ap, int);

			neg = v < 0;
			u = neg ? -(unsigned long)v : (unsigned long)v;
			break;
		}
		case 'x':
		case 'X':
			base = 16;
			/* fall through */
		case 'u':
			u = lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
			break;
		default:			/* (not ours: as it is) */
			put(&o, '%');
			if (*fmt)
				put(&o, *fmt);
			else
				fmt--;
			continue;
		}
		s = num + sizeof(num);
		do {
			int d = u % base;

			*--s = d < 10 ? '0' + d : (*fmt == 'X' ? 'A' : 'a') + d - 10;
			u /= base;
		} while (u);
		len = num + sizeof(num) - s + neg;
		if (!left && !zero)
			pad(&o, ' ', width - len);
		if (neg)
			put(&o, '-');
		if (!left && zero)
			pad(&o, '0', width - len);
		while (s < num + sizeof(num))
			put(&o, *s++);
		if (left)
			pad(&o, ' ', width - len);
	}
	if (size)
		buf[o.n < size ? o.n : size - 1] = 0;
	return o.n;
}

int nug_snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = nug_vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}

int nug_sprintf(char *buf, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = nug_vsnprintf(buf, 1 << 16, fmt, ap);
	va_end(ap);
	return n;
}

/* files: an fd, and a little read buffer for fgets */
struct nug_file {
	int fd;
	int n, at;
	int err, eof;
	char b[128];
};

NUG_FILE *nug_fopen(const char *path, const char *mode)
{
	int flags = mode[0] == 'r' ? O_RDONLY :
		    mode[0] == 'w' ? O_WRONLY | O_CREAT | O_TRUNC : O_WRONLY | O_CREAT | O_APPEND;
	NUG_FILE *f;

	if (mode[0] && mode[1] == '+')
		flags = (flags & ~(O_WRONLY | O_RDONLY)) | O_RDWR;
	f = malloc(sizeof(*f));
	if (!f)
		return NULL;
	f->fd = open(path, flags, 0644);
	if (f->fd < 0) {
		free(f);
		return NULL;
	}
	f->n = f->at = f->err = f->eof = 0;
	return f;
}

int nug_fclose(NUG_FILE *f)
{
	int r = close(f->fd);

	free(f);
	return r ? -1 : 0;
}

char *nug_fgets(char *s, int n, NUG_FILE *f)
{
	int k = 0;

	while (k < n - 1) {
		if (f->at == f->n) {
			f->n = read(f->fd, f->b, sizeof(f->b));
			f->at = 0;
			if (f->n <= 0) {
				if (f->n < 0)
					f->err = 1;
				else
					f->eof = 1;
				f->n = 0;
				break;
			}
		}
		s[k++] = f->b[f->at++];
		if (s[k - 1] == '\n')
			break;
	}
	if (!k)
		return NULL;
	s[k] = 0;
	return s;
}

size_t nug_fwrite(const void *p, size_t size, size_t n, NUG_FILE *f)
{
	size_t len = size * n, done = 0;

	while (done < len) {
		ssize_t w = write(f->fd, (const char *)p + done, len - done);

		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0) {
			f->err = 1;
			break;
		}
		done += w;
	}
	return size ? done / size : 0;
}

int nug_fputs(const char *s, NUG_FILE *f)
{
	size_t n = strlen(s);

	return nug_fwrite(s, 1, n, f) == n ? 0 : -1;
}

int nug_fprintf(NUG_FILE *f, const char *fmt, ...)
{
	char b[256];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = nug_vsnprintf(b, sizeof(b), fmt, ap);
	va_end(ap);
	if (n >= (int)sizeof(b))
		n = sizeof(b) - 1;
	return nug_fwrite(b, 1, n, f) == (size_t)n ? n : -1;
}

int nug_fputc(int c, NUG_FILE *f)
{
	unsigned char b = c;

	return nug_fwrite(&b, 1, 1, f) == 1 ? b : -1;
}

int nug_ferror(NUG_FILE *f) { return f->err; }
int nug_feof(NUG_FILE *f) { return f->eof; }
