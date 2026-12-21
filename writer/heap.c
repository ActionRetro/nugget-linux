/*
 * NugWrite's memory: arenas from mmap (no malloc: on the Plus and the Lisa
 * uClibc's brings sysconf and stdio, and gives each block an mmap of its
 * own), each cut into blocks by boundary tags -- a word before and after
 * each, its size and whether it's used -- first fit, freed blocks joined
 * to their free neighbors. Arenas are added as needed, 64 KB at a time
 * (or as big as a request), and kept.
 *
 * Also the growing buffer, and the text helpers every part uses.
 */
#include "nw.h"
#ifdef NW_HOST
#include <stdlib.h>
#else
#include <sys/mman.h>
#endif

int nw_oom;

#define USED	1u
#define ARENA	(64u * 1024)
#define MINB	16u

struct arena { struct arena *next; u32 size; };
static struct arena *arenas;
static u32 *rover;		/* (a free block to start looking from) */

/* a block: u32 head (size | USED), the user's bytes, u32 foot (the same);
 * sizes include both tags, multiples of 4; an arena ends in a used 0 */
static u32 *next_b(u32 *b) { return (u32 *)((u8 *)b + (*b & ~USED)); }

static struct arena *arena_new(u32 want)
{
	u32 size = want + 32 > ARENA ? (want + 32 + 4095) & ~4095u : ARENA;
	struct arena *a;
	u32 *b;

#ifdef NW_HOST
	a = malloc(size);
	if (!a)
		return NULL;
#else
	a = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (a == MAP_FAILED)
		return NULL;
#endif
	a->size = size;
	a->next = arenas;
	arenas = a;
	b = (u32 *)(a + 1);
	b[0] = USED | 0;		/* (a start fence: "used", size 0... */
	b++;				/* ...one word) */
	{
		u32 n = size - sizeof(*a) - 8;	/* (less the two fences) */

		n &= ~3u;
		b[0] = n;
		*(u32 *)((u8 *)b + n - 4) = n;
		*(u32 *)((u8 *)b + n) = USED;	/* the end fence */
	}
	rover = b;
	return a;
}

static void *take(u32 *b, u32 need)
{
	u32 sz = *b;

	if (sz - need >= MINB) {	/* (split: the rest stays free) */
		u32 *r = (u32 *)((u8 *)b + need);

		r[0] = sz - need;
		*(u32 *)((u8 *)r + sz - need - 4) = sz - need;
		sz = need;
	}
	b[0] = sz | USED;
	*(u32 *)((u8 *)b + sz - 4) = sz | USED;
	rover = next_b(b);
	return b + 1;
}

static void *find(u32 need)
{
	struct arena *a;
	u32 *b;

	/* from the rover to its arena's end, then every arena */
	if (rover)
		for (b = rover; *b != USED; b = next_b(b))
			if (!(*b & USED) && *b >= need)
				return take(b, need);
	for (a = arenas; a; a = a->next)
		for (b = (u32 *)(a + 1) + 1; *b != USED; b = next_b(b))
			if (!(*b & USED) && *b >= need)
				return take(b, need);
	return NULL;
}

void *nw_alloc(unsigned n)
{
	u32 need = ((u32)n + 8 + 3) & ~3u;
	void *p;

	if (need < MINB)
		need = MINB;
	p = find(need);
	if (!p) {
		if (!arena_new(need)) {
			nw_oom = 1;
			return NULL;
		}
		p = find(need);
	}
#ifdef NW_JUNK
	if (p)
		memset(p, 0xA5, n);	/* (a test's: what's read before it's written shows) */
#endif
	return p;
}

void *nw_zalloc(unsigned n)
{
	void *p = nw_alloc(n);

	if (p)
		memset(p, 0, n);
	return p;
}

void nw_free(void *p)
{
	u32 *b, sz, *nb;

	if (!p)
		return;
	b = (u32 *)p - 1;
	sz = *b & ~USED;
	nb = (u32 *)((u8 *)b + sz);
	if (!(*nb & USED))			/* the next one free: joined */
		sz += *nb;
	if (!(b[-1] & USED)) {			/* the one before free */
		u32 psz = b[-1];

		b = (u32 *)((u8 *)b - psz);
		sz += psz;
	}
	b[0] = sz;
	*(u32 *)((u8 *)b + sz - 4) = sz;
	rover = b;
}

void *nw_realloc(void *p, unsigned n)
{
	u32 *b, have;
	void *q;

	if (!p)
		return nw_alloc(n);
	b = (u32 *)p - 1;
	have = (*b & ~USED) - 8;
	if (n <= have)
		return p;
	{					/* grown into a free next block */
		u32 need = ((u32)n + 8 + 3) & ~3u, sz = *b & ~USED;
		u32 *nb = (u32 *)((u8 *)b + sz);

		if (!(*nb & USED) && sz + *nb >= need) {
			u32 all = sz + *nb;

			if (rover == nb)
				rover = NULL;
			b[0] = all;
			*(u32 *)((u8 *)b + all - 4) = all;
			take(b, need);
			return p;
		}
	}
	q = nw_alloc(n);
	if (!q)
		return NULL;
	memcpy(q, p, have);
	nw_free(p);
	return q;
}

unsigned nw_heap_free(void)
{
	struct arena *a;
	u32 *b, f = 0;

	for (a = arenas; a; a = a->next)
		for (b = (u32 *)(a + 1) + 1; *b != USED; b = next_b(b))
			if (!(*b & USED))
				f += *b - 8;
	return f;
}

/* ---- the growing buffer ---- */

void b_put(struct buf *b, const void *s, unsigned n)
{
	if (b->n + n + 1 > b->cap) {
		unsigned c = b->cap ? b->cap : 256;
		u8 *q;

		while (c < b->n + n + 1)
			c += c / 2 + 256;
		q = nw_realloc(b->p, c);
		if (!q)
			return;			/* (nw_oom says) */
		b->p = q;
		b->cap = c;
	}
	memcpy(b->p + b->n, s, n);
	b->n += n;
	b->p[b->n] = 0;
}

void b_putc(struct buf *b, int c)
{
	u8 ch = c;

	b_put(b, &ch, 1);
}

void b_puts(struct buf *b, const char *s)
{
	b_put(b, s, strlen(s));
}

void b_num(struct buf *b, int v)
{
	char t[12];
	int i = 11;
	unsigned u = v < 0 ? -(unsigned)v : (unsigned)v;

	t[i] = 0;
	do
		t[--i] = '0' + u % 10;
	while ((u /= 10));
	if (v < 0)
		t[--i] = '-';
	b_puts(b, t + i);
}

void b_free(struct buf *b)
{
	nw_free(b->p);
	b->p = NULL;
	b->n = b->cap = 0;
}

void b_utf8(struct buf *b, int c)
{
	unsigned u = cp_to_uni(c);
	u8 t[3];

	if (u < 0x80)
		b_putc(b, u);
	else if (u < 0x800) {
		t[0] = 0xC0 | u >> 6, t[1] = 0x80 | (u & 63);
		b_put(b, t, 2);
	} else {
		t[0] = 0xE0 | u >> 12, t[1] = 0x80 | (u >> 6 & 63), t[2] = 0x80 | (u & 63);
		b_put(b, t, 3);
	}
}

void b_xml(struct buf *b, const u8 *s, int n)
{
	int i;

	for (i = 0; i < n; i++)
		switch (s[i]) {
		case '<': b_puts(b, "&lt;"); break;
		case '>': b_puts(b, "&gt;"); break;
		case '&': b_puts(b, "&amp;"); break;
		case '"': b_puts(b, "&quot;"); break;
		default:
			if (s[i] >= 32 || s[i] == '\t')
				b_utf8(b, s[i]);
		}
}

/* ---- Windows-1252 ---- */

static const u16 cp80[32] = {
	0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
	0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
};

unsigned cp_to_uni(int c)
{
	c &= 255;
	if (c >= 0x80 && c < 0xA0)
		return cp80[c - 0x80] ? cp80[c - 0x80] : '?';
	return c;
}

int cp_from_uni(unsigned u)
{
	int i;

	if (u < 0x80 || (u >= 0xA0 && u < 0x100))
		return u;
	for (i = 0; i < 32; i++)
		if (cp80[i] == u)
			return 0x80 + i;
	switch (u) {
	case 0x2002: case 0x2003: case 0x2009: case 0x200A: case 0x202F: case 0x2007:
		return ' ';
	case 0x2010: case 0x2011: case 0x2212:
		return '-';
	case 0x2032: return '\'';
	case 0x2033: return '"';
	case 0x25CF: case 0x25AA: case 0x25E6: case 0x2023: case 0x2043: case 0xF0B7:
	case 0x00B7:
		return 0x95;		/* (bullets, Word's Symbol one too) */
	case 0x200B: case 0x200C: case 0x200D: case 0xFEFF: case 0x00AD:
		return -2;		/* (nothing: zero widths) */
	}
	return -1;
}

unsigned utf8_get(const u8 **pp, const u8 *end)
{
	const u8 *p = *pp;
	unsigned u = *p++;

	if (u >= 0xC0 && u < 0xE0 && p < end) {
		u = (u & 31) << 6 | (*p++ & 63);
	} else if (u >= 0xE0 && u < 0xF0 && p + 1 < end) {
		u = (u & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63);
		p += 2;
	} else if (u >= 0xF0 && p + 2 < end) {
		u = (u & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63);
		p += 3;
	}
	*pp = p;
	return u;
}

int nw_atoi(const char *s, int n)
{
	int v = 0, neg = 0, i = 0;

	if (n < 0)
		n = 0x7fff;
	while (i < n && s[i] == ' ')
		i++;
	if (i < n && (s[i] == '-' || s[i] == '+'))
		neg = s[i++] == '-';
	for (; i < n && s[i] >= '0' && s[i] <= '9'; i++)
		v = v * 10 + s[i] - '0';
	return neg ? -v : v;
}

int nw_strncasecmp(const char *a, const char *b, int n)
{
	int i;

	for (i = 0; i < n; i++) {
		int x = a[i], y = b[i];

		if (x >= 'A' && x <= 'Z')
			x += 32;
		if (y >= 'A' && y <= 'Z')
			y += 32;
		if (x != y)
			return x - y;
		if (!x)
			return 0;
	}
	return 0;
}
