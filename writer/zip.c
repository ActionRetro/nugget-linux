/*
 * Deflate's inflate (RFC 1951), small and slow enough: Huffman codes
 * decoded a bit at a time through counts per length, as zlib's puff.c
 * does -- no tables to build beyond the counts and symbols. For the
 * fonts (mkfonts.py) and the zips a .docx and an .odt are.
 *
 * And zips: a member found by the central directory and inflated (or
 * stored); written stored, with CRC-32s.
 */
#include "nw.h"

struct inf {
	const u8 *s;
	unsigned sn, si;
	u8 *d;
	unsigned dn, di;
	u32 bits;
	int nb;
	int bad;
};

static int bits(struct inf *z, int n)
{
	u32 v = z->bits;

	while (z->nb < n) {
		if (z->si >= z->sn) {
			z->bad = 1;
			return 0;
		}
		v |= (u32)z->s[z->si++] << z->nb;
		z->nb += 8;
	}
	z->bits = v >> n;
	z->nb -= n;
	return v & ((1u << n) - 1);
}

struct huff { s16 count[16]; s16 sym[288]; };

static int decode(struct inf *z, const struct huff *h)
{
	int code = 0, first = 0, index = 0, len, c;

	for (len = 1; len < 16; len++) {
		code |= bits(z, 1);
		c = h->count[len];
		if (code - c < first)
			return h->sym[index + (code - first)];
		index += c;
		first += c;
		first <<= 1;
		code <<= 1;
		if (z->bad)
			return -1;
	}
	z->bad = 1;
	return -1;
}

static void build(struct huff *h, const u8 *len, int n)
{
	s16 offs[16];
	int i;

	memset(h->count, 0, sizeof(h->count));
	for (i = 0; i < n; i++)
		h->count[len[i]]++;
	h->count[0] = 0;
	offs[1] = 0;
	for (i = 1; i < 15; i++)
		offs[i + 1] = offs[i] + h->count[i];
	for (i = 0; i < n; i++)
		if (len[i])
			h->sym[offs[len[i]]++] = i;
}

static const u16 lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const u8 lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const u16 dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
	257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const u8 dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(struct inf *z, const struct huff *lh, const struct huff *dh)
{
	for (;;) {
		int s = decode(z, lh);

		if (s < 0 || z->bad)
			return -1;
		if (s < 256) {
			if (z->di >= z->dn)
				return -1;
			z->d[z->di++] = s;
		} else if (s == 256) {
			return 0;
		} else {
			int len, dist;

			s -= 257;
			if (s >= 29)
				return -1;
			len = lbase[s] + bits(z, lext[s]);
			s = decode(z, dh);
			if (s < 0 || s >= 30)
				return -1;
			dist = dbase[s] + bits(z, dext[s]);
			if ((unsigned)dist > z->di || z->di + len > z->dn)
				return -1;
			while (len--) {
				z->d[z->di] = z->d[z->di - dist];
				z->di++;
			}
		}
	}
}

int nw_inflate(const u8 *src, unsigned slen, u8 *dst, unsigned dlen)
{
	static struct huff lh, dh;	/* (static: 1.2 KB off a 4 KB stack) */
	struct inf z;
	int last;

	memset(&z, 0, sizeof(z));
	z.s = src, z.sn = slen, z.d = dst, z.dn = dlen;
	do {
		int type;

		last = bits(&z, 1);
		type = bits(&z, 2);
		if (z.bad)
			return -1;
		if (type == 0) {		/* stored */
			unsigned n;

			z.bits = 0, z.nb = 0;
			if (z.si + 4 > z.sn)
				return -1;
			n = z.s[z.si] | z.s[z.si + 1] << 8;
			z.si += 4;
			if (z.si + n > z.sn || z.di + n > z.dn)
				return -1;
			memcpy(z.d + z.di, z.s + z.si, n);
			z.si += n, z.di += n;
		} else if (type == 1) {		/* the fixed codes */
			u8 l[288];
			int i;

			for (i = 0; i < 144; i++) l[i] = 8;
			for (; i < 256; i++) l[i] = 9;
			for (; i < 280; i++) l[i] = 7;
			for (; i < 288; i++) l[i] = 8;
			build(&lh, l, 288);
			for (i = 0; i < 30; i++) l[i] = 5;
			build(&dh, l, 30);
			if (codes(&z, &lh, &dh))
				return -1;
		} else if (type == 2) {		/* codes of its own */
			static const u8 ord[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			u8 l[320];
			int nlen = bits(&z, 5) + 257, ndist = bits(&z, 5) + 1, ncode = bits(&z, 4) + 4, i;

			if (nlen > 286 || ndist > 30)
				return -1;
			memset(l, 0, 19);
			for (i = 0; i < ncode; i++)
				l[ord[i]] = bits(&z, 3);
			build(&lh, l, 19);
			for (i = 0; i < nlen + ndist; ) {
				int s = decode(&z, &lh), rep = 0, v = 0;

				if (s < 0)
					return -1;
				if (s < 16) {
					l[i++] = s;
					continue;
				}
				if (s == 16) {
					if (!i)
						return -1;
					v = l[i - 1];
					rep = 3 + bits(&z, 2);
				} else if (s == 17)
					rep = 3 + bits(&z, 3);
				else
					rep = 11 + bits(&z, 7);
				if (i + rep > nlen + ndist)
					return -1;
				while (rep--)
					l[i++] = v;
			}
			build(&lh, l, nlen);
			build(&dh, l + nlen, ndist);
			if (codes(&z, &lh, &dh))
				return -1;
		} else
			return -1;
	} while (!last);
	return z.di;
}

u32 nw_crc32(u32 crc, const u8 *p, unsigned n)
{
	static u32 t[16] = {
		0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4,
		0x4db26158, 0x5005713c, 0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
		0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c };

	crc = ~crc;
	while (n--) {
		crc ^= *p++;
		crc = crc >> 4 ^ t[crc & 15];
		crc = crc >> 4 ^ t[crc & 15];
	}
	return ~crc;
}

/* ---- reading a zip ---- */

static unsigned le16(const u8 *p) { return p[0] | p[1] << 8; }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

u8 *zip_get(const u8 *zip, unsigned zlen, const char *name, unsigned *len)
{
	unsigned i, nl = strlen(name), cd, ne, k;

	if (zlen < 22)
		return NULL;
	/* the end of the central directory: from the end back (a comment) */
	for (i = zlen - 22; ; i--) {
		if (le32(zip + i) == 0x06054b50)
			break;
		if (!i || zlen - i > 22 + 65535)
			return NULL;
	}
	ne = le16(zip + i + 10);
	cd = le32(zip + i + 16);
	for (k = 0; k < ne && cd + 46 <= zlen; k++) {
		const u8 *c = zip + cd;
		unsigned fl = le16(c + 28), xl = le16(c + 30), cl = le16(c + 32);

		if (le32(c) != 0x02014b50)
			return NULL;
		if (fl == nl && cd + 46 + fl <= zlen && !memcmp(c + 46, name, nl)) {
			unsigned meth = le16(c + 10);
			u32 csz = le32(c + 20), usz = le32(c + 24), lo = le32(c + 42);
			const u8 *l = zip + lo;
			u8 *out;
			unsigned data;

			if (lo + 30 > zlen || le32(l) != 0x04034b50)
				return NULL;
			data = lo + 30 + le16(l + 26) + le16(l + 28);
			if (data + csz > zlen || usz > 0x7fffffff)
				return NULL;
			out = nw_alloc(usz + 1);
			if (!out)
				return NULL;
			if (meth == 0) {
				memcpy(out, zip + data, usz);
			} else if (meth != 8 || nw_inflate(zip + data, csz, out, usz) != (int)usz) {
				nw_free(out);
				return NULL;
			}
			out[usz] = 0;
			if (len)
				*len = usz;
			return out;
		}
		cd += 46 + fl + xl + cl;
	}
	return NULL;
}

/* ---- writing one, stored ---- */

static void w16(struct buf *b, unsigned v) { b_putc(b, v); b_putc(b, v >> 8); }
static void w32(struct buf *b, u32 v) { w16(b, v & 0xffff); w16(b, v >> 16); }

void zipw_add(struct zipw *z, const char *name, const u8 *data, unsigned n)
{
	struct buf *b = &z->out;
	unsigned nl = strlen(name);
	u32 crc = nw_crc32(0, data, n);

	if (z->n >= ZIPW_MAX)
		return;
	z->e[z->n].name = name;
	z->e[z->n].crc = crc;
	z->e[z->n].size = n;
	z->e[z->n].off = b->n;
	z->n++;
	w32(b, 0x04034b50);
	w16(b, 10);		/* (version needed: 1.0) */
	w16(b, 0);		/* flags */
	w16(b, 0);		/* stored */
	w16(b, 0); w16(b, 0x21);	/* (the time, the date: 1980) */
	w32(b, crc);
	w32(b, n);
	w32(b, n);
	w16(b, nl);
	w16(b, 0);
	b_put(b, name, nl);
	b_put(b, data, n);
}

void zipw_end(struct zipw *z)
{
	struct buf *b = &z->out;
	u32 cd = b->n;
	int i;

	for (i = 0; i < z->n; i++) {
		unsigned nl = strlen(z->e[i].name);

		w32(b, 0x02014b50);
		w16(b, 20);
		w16(b, 10);
		w16(b, 0);
		w16(b, 0);
		w16(b, 0); w16(b, 0x21);
		w32(b, z->e[i].crc);
		w32(b, z->e[i].size);
		w32(b, z->e[i].size);
		w16(b, nl);
		w16(b, 0); w16(b, 0); w16(b, 0); w16(b, 0);
		w32(b, 0);
		w32(b, z->e[i].off);
		b_put(b, z->e[i].name, nl);
	}
	{
		u32 cdsize = b->n - cd;

		w32(b, 0x06054b50);
		w16(b, 0); w16(b, 0);
		w16(b, z->n); w16(b, z->n);
		w32(b, cdsize);
	}
	w32(b, cd);
	w16(b, 0);
}
