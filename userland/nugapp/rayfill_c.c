/*
 * Time Guy 3D's innermost work in C: rayfill.S's functions, the same
 * results to the byte, for the PowerPC card's build (no 68000 there).
 * Each as its routine in rayfill.S does it -- its 16-bit multiplies and
 * divides, their truncations, a divu.w's overflow (the dividend's low word
 * kept), the texture's place a 16.16 long whose whole part indexes as a
 * short. See rayfill.S for what each draws.
 */
#include <stdint.h>
#include <string.h>

/* (stores to the screen, only 2-byte aligned there) */
typedef uint16_t u16a __attribute__((aligned(2), may_alias));
typedef uint32_t u32a __attribute__((aligned(2), may_alias));

/* raycast.c's, as there (struct col's layout the compiler's: its fields
 * named here, not rayfill.S's offsets) */
struct col {
	short top, bot, lvl, shade;
	const unsigned char *tex;
	long v, dv;
	short side;
	const char *cell;
	short h;
};
struct ray_in {
	short dx, dy, plx, ply;
	long px, py;
	short fx, fy;
	const char *here;
	long rh;
	const short *camtab;
	const unsigned char *tex;
	const long *recip;
	long cols;
	struct col *out;
	long stride;
};

void cast_cols(struct ray_in *in);
void clear_rows(unsigned char *p, long rows, long stride, long bytes, long v);
void copy_w(unsigned char *dst, const unsigned char *src, long rows, long stride, long bytes,
	    long sstride);
void tex_col_w(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph, long stride);
void spr_col_w(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph, long stride);
void tex_col64(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph);
void spr_col64(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph);
void tex_col64w(unsigned char *p, long n, const unsigned char *t, const unsigned short *nt2, long v,
		long dv, long ph);
void tex_col64q(unsigned char *p, long n, const unsigned char *t, const unsigned long *nt4, long v,
		long dv, long ph);
void spr_col64l(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
		long dv, long ph);
void spr_col64r(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
		long dv, long ph);
void spr_col64p(unsigned char *p, long n, const unsigned char *tl, const unsigned char *tr,
		const unsigned char *ntl, const unsigned char *ntr, long v, long dv, long ph);

/* the 68000's divu.w: 32 / 16, the quotient a word -- over 65535 (or by 0,
 * a trap there; never asked), the dividend's low word, as it's left */
static inline uint32_t divu_w(uint32_t a, uint32_t b)
{
	uint32_t q;

	if (!b)
		return a & 0xffff;
	q = a / b;
	return q > 0xffff ? a & 0xffff : q;
}

/* (the texture's place: v's whole part, a short) */
#define TX(t, v)	((t)[(int16_t)((v) >> 16)])

void cast_cols(struct ray_in *in)
{
	const short *cam = in->camtab;
	const unsigned char *const *texs = (const unsigned char *const *)(const void *)in->tex;
	struct col *o = in->out;
	uint32_t left = (uint32_t)in->cols;

	do {
		short c = *cam++;
		short rx = (short)((short)(((long)c * in->plx) >> 14) + in->dx);
		short ry = (short)((short)(((long)c * in->ply) >> 14) + in->dy);
		uint32_t ax = (uint16_t)(rx < 0 ? -rx : rx), ay = (uint16_t)(ry < 0 ? -ry : ry);
		uint32_t fxp = (uint16_t)(rx < 0 ? in->fx : 256 - in->fx);
		uint32_t fyp = (uint16_t)(ry < 0 ? in->fy : 256 - in->fy);
		int sx = rx < 0 ? -1 : 1, sy = ry < 0 ? -33 : 33;
		uint32_t sdx = ax ? fxp * ay : 0x7fffffff, sdy = ay ? fyp * ax : 0x7fffffff;
		uint32_t ddx = ay << 8, ddy = ax << 8;
		const char *q = in->here;
		uint32_t nx = 0, ny = 0, d, h, col, dv, v, rh = (uint32_t)in->rh;
		int n = 80, side, kind;
		long top, bot, p, d5;

		for (;;) {		/* (through the map: 80 steps at most) */
			if ((int32_t)sdx < (int32_t)sdy) {
				sdx += ddx, q += sx, nx++;
				if (*q || --n == 0) {
					side = 0;
					break;
				}
			} else {
				sdy += ddy, q += sy, ny++;
				if (*q || --n == 0) {
					side = 1;
					break;
				}
			}
		}
		if (side == 0)		/* (fx' + 256 (lines - 1)) * 16384 / |rx| */
			d = divu_w((fxp + (((nx - 1) << 8) & 0xffff)) << 14, ax);
		else
			d = divu_w((fyp + (((ny - 1) << 8) & 0xffff)) << 14, ay);
		o->side = (short)side;
		o->cell = q;
		if (d < 32)
			d = 32;
		if (d > 40960)
			d = 40960;
		h = divu_w(rh << 8, d);
		o->h = (short)h;
		top = (long)(rh >> 1) - (long)(h >> 1);
		bot = top + (long)h;
		d5 = d > 32767 ? 32767 : d;	/* (where on the block: its texture's column) */
		if (side == 0) {
			p = ((d5 * ry) >> 14) + in->py;
			col = (p & 255) >> 2;
			if (rx > 0)
				col = 63 - col;
		} else {
			p = ((d5 * rx) >> 14) + in->px;
			col = (p & 255) >> 2;
			if (ry < 0)
				col = 63 - col;
		}
		kind = *(const unsigned char *)q - 1;
		if (kind < 0 || kind > 12)
			kind = 0;
		o->tex = texs[kind] + (col << 6);
		dv = (uint32_t)in->recip[h];
		o->dv = (long)dv;
		v = 0;
		if (top < 0) {		/* (where the view's top cuts it) */
			uint32_t r = (uint16_t)-top;

			v = ((((dv >> 16) & 0xffff) * r) << 16) + (dv & 0xffff) * r;
			top = 0;
		}
		o->v = (long)v;
		if (bot > (long)rh)
			bot = (long)rh;
		o->top = (short)top;
		o->bot = (short)bot;
		v = (d >> 9) + side;
		o->shade = (short)(v > 8 ? 8 : v);
		v = (d >> 7) + 1 + 2 * side;
		o->lvl = (short)(v > 14 ? 14 : v);
		o = (struct col *)((char *)o + in->stride);
	} while (--left);
}

/* (a row's bytes as the 68000's loops did them: 32s, a 16, then 8 if any
 * left -- all of them, for a multiple of 8) */
static inline long clr_len(long b)
{
	long w = 0;

	if (b >= 32)
		w = b & ~31L;
	if (b - w >= 16)
		w += 16;
	return b - w ? w + 8 : w;
}

void clear_rows(unsigned char *p, long rows, long stride, long bytes, long v)
{
	long w = clr_len(bytes);
	unsigned char *e;

	if (rows <= 0)
		return;
	if (((uint32_t)v >> 8 | ((uint32_t)v & 0xff) << 24) == (uint32_t)v) {	/* (one byte: 0, -1) */
		for (; rows > 0; rows--, p += stride)
			memset(p + bytes - w, (int)(v & 0xff), (size_t)w);
		return;
	}
	for (; rows > 0; rows--, p += stride) {
		long i;

		e = p + bytes - w;
		for (i = 0; i < w; i += 4)
			*(u32a *)(e + i) = (uint32_t)v;
	}
}

void copy_w(unsigned char *dst, const unsigned char *src, long rows, long stride, long bytes,
	    long sstride)
{
	long w = bytes >= 16 ? (bytes & ~15L) + (bytes & 15 ? 8 : 0) : bytes ? 8 : 0;
	uint32_t k;

	if (rows <= 0)
		return;
	for (k = ((uint32_t)(rows - 1) & 0xffff) + 1; k; k--, dst += stride, src += sstride)
		memcpy(dst, src, (size_t)w);		/* (dbra: rows a word's) */
}

/*
 * A window's (tex_col_w, spr_col_w): the dither table's index a word as
 * the 68000 had it, v's top byte over the texel (0 for v under 2^24, as
 * always).
 */
#define NTW(v, x)	((int16_t)((((v) >> 16) & 0xff00) | (x)))

void tex_col_w(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph, long stride)
{
	uint32_t pv = (uint32_t)v, d = (uint32_t)dv;
	long s2 = 2 * stride;
	const unsigned char *x;

	if (n <= 0)
		return;
	n = (long)(((uint32_t)(n - 1) & 0xffff) + 1);	/* (dbra) */
	if (ph)
		goto two;
	for (;;) {
		x = nt + NTW(pv, TX(t, pv));
		p[0] = x[0], p[stride] = x[1];
		p += s2, pv += d;
		if (!--n)
			return;
two:
		x = nt + NTW(pv, TX(t, pv));
		p[0] = x[2], p[stride] = x[3];
		p += s2, pv += d;
		if (!--n)
			return;
	}
}

void spr_col_w(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph, long stride)
{
	uint32_t pv = (uint32_t)v, d = (uint32_t)dv;
	long s2 = 2 * stride;
	const unsigned char *x;
	unsigned c;

	if (n <= 0)
		return;
	n = (long)(((uint32_t)(n - 1) & 0xffff) + 1);
	if (ph)
		goto two;
	for (;;) {
		if ((c = TX(t, pv)) != 255) {
			x = nt + NTW(pv, c);
			p[0] = x[0], p[stride] = x[1];
		}
		p += s2, pv += d;
		if (!--n)
			return;
two:
		if ((c = TX(t, pv)) != 255) {
			x = nt + NTW(pv, c);
			p[0] = x[2], p[stride] = x[3];
		}
		p += s2, pv += d;
		if (!--n)
			return;
	}
}

/*
 * Full screen's (rows 64 bytes apart): a picture row's two screen rows its
 * dither's rows k and k + 1 -- k 2 for the first if ph, then 0, 2, 0, ...
 * (n under 2^19, as the 68000's dbra counts).
 */
#define COL64_BODY(ROW)							\
	uint32_t pv = (uint32_t)v, d = (uint32_t)dv;			\
									\
	if (n <= 0)							\
		return;							\
	if (ph) {							\
		ROW(2, 0);						\
		p += 128, n--;						\
	}								\
	for (; n >= 2; n -= 2, p += 256) {				\
		ROW(0, 0);						\
		ROW(2, 128);						\
	}								\
	if (n)								\
		ROW(0, 0);

void tex_col64(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph)
{
#define R(k, o)	do { const unsigned char *x = nt + TX(t, pv);			\
		p[o] = x[k], p[(o) + 64] = x[(k) + 1]; pv += d; } while (0)
	COL64_BODY(R)
#undef R
}

void spr_col64(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
	       long dv, long ph)
{
#define R(k, o)	do { unsigned c = TX(t, pv);						\
		if (c != 255) { const unsigned char *x = nt + c;			\
			p[o] = x[k], p[(o) + 64] = x[(k) + 1]; }			\
		pv += d; } while (0)
	COL64_BODY(R)
#undef R
}

/* (two columns: texels under 128, as walls' are -- levels times 4) */
void tex_col64w(unsigned char *p, long n, const unsigned char *t, const unsigned short *nt2, long v,
		long dv, long ph)
{
#define R(k, o)	do { const unsigned short *x = nt2 + TX(t, pv);			\
		*(u16a *)(p + (o)) = x[k], *(u16a *)(p + (o) + 64) = x[(k) + 1];	\
		pv += d; } while (0)
	COL64_BODY(R)
#undef R
}

void tex_col64q(unsigned char *p, long n, const unsigned char *t, const unsigned long *nt4, long v,
		long dv, long ph)
{
#define R(k, o)	do { const unsigned long *x = nt4 + TX(t, pv);			\
		*(u32a *)(p + (o)) = (uint32_t)x[k];					\
		*(u32a *)(p + (o) + 64) = (uint32_t)x[(k) + 1]; pv += d; } while (0)
	COL64_BODY(R)
#undef R
}

/* (half a byte: m its pixels, the rest kept) */
#define RN(k, o, m) do { unsigned c = TX(t, pv);					\
		if (c != 255) { const unsigned char *x = nt + c;			\
			p[o] = (p[o] & (unsigned char)~(m)) | (x[k] & (m));		\
			p[(o) + 64] = (p[(o) + 64] & (unsigned char)~(m)) | (x[(k) + 1] & (m)); } \
		pv += d; } while (0)

void spr_col64l(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
		long dv, long ph)
{
#define R(k, o)	RN(k, o, 0xf0)
	COL64_BODY(R)
#undef R
}

void spr_col64r(unsigned char *p, long n, const unsigned char *t, const unsigned char *nt, long v,
		long dv, long ph)
{
#define R(k, o)	RN(k, o, 0x0f)
	COL64_BODY(R)
#undef R
}

/* two half columns in a byte: both there, the byte whole; one, its half */
void spr_col64p(unsigned char *p, long n, const unsigned char *tl, const unsigned char *tr,
		const unsigned char *ntl, const unsigned char *ntr, long v, long dv, long ph)
{
#define R(k, o)	do { int i = (int16_t)(pv >> 16);					\
		unsigned a = tl[i], b = tr[i];						\
		if (a != 255) {								\
			if (b != 255) {							\
				p[o] = ntl[(k) + a] | ntr[(k) + b];			\
				p[(o) + 64] = ntl[(k) + 1 + a] | ntr[(k) + 1 + b];	\
			} else {							\
				p[o] = (p[o] & 0x0f) | ntl[(k) + a];			\
				p[(o) + 64] = (p[(o) + 64] & 0x0f) | ntl[(k) + 1 + a];	\
			}								\
		} else if (b != 255) {							\
			p[o] = (p[o] & 0xf0) | ntr[(k) + b];				\
			p[(o) + 64] = (p[(o) + 64] & 0xf0) | ntr[(k) + 1 + b];		\
		}									\
		pv += d; } while (0)
	COL64_BODY(R)
#undef R
}
