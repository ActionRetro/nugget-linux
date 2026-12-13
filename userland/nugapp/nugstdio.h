/*
 * nugstdio.h: the small part of stdio a desktop app may want, without
 * the C library's (its printf alone is ~15 KB with floats and buffers): a
 * formatter for %s %.Ns %d %ld %u %lu %x %c %% (widths, '-' and '0'), and
 * files on plain fds (fopen, fgets, fputs, fputc, fwrite, fprintf, ferror,
 * feof, fclose).
 *
 * To use it in place of <stdio.h>'s, build with -include nugstdio.h: it
 * includes <stdio.h> first, then names its own in place of those.
 */
#ifndef NUGSTDIO_H
#define NUGSTDIO_H

#include <stdio.h>
#include <stdarg.h>

int nug_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int nug_snprintf(char *buf, size_t size, const char *fmt, ...);
int nug_sprintf(char *buf, const char *fmt, ...);

typedef struct nug_file NUG_FILE;
NUG_FILE *nug_fopen(const char *path, const char *mode);
int nug_fclose(NUG_FILE *f);
char *nug_fgets(char *s, int n, NUG_FILE *f);
int nug_fputs(const char *s, NUG_FILE *f);
size_t nug_fwrite(const void *p, size_t size, size_t n, NUG_FILE *f);
int nug_fprintf(NUG_FILE *f, const char *fmt, ...);
int nug_fputc(int c, NUG_FILE *f);
int nug_ferror(NUG_FILE *f);
int nug_feof(NUG_FILE *f);

#ifndef NUGSTDIO_IMPL
#undef vsnprintf
#undef snprintf
#undef sprintf
#define vsnprintf	nug_vsnprintf
#define snprintf	nug_snprintf
#define sprintf		nug_sprintf
#define FILE		NUG_FILE
#define fopen		nug_fopen
#define fclose		nug_fclose
#define fgets		nug_fgets
#define fputs		nug_fputs
#define fwrite		nug_fwrite
#define fprintf		nug_fprintf
#undef putc
#undef fputc
#undef ferror
#undef feof
#define putc		nug_fputc
#define fputc		nug_fputc
#define ferror		nug_ferror
#define feof		nug_feof
#endif

#endif
