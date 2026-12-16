/*
 * nugp256.c: NIST P-256 (secp256r1) for mbedTLS, quick on a 68030 --
 * Nugget Linux's, for Dillo's HTTPS on the SE/30, where mbedTLS's own
 * (its bignums: general, constant time, allocating) took 6.8 s for a
 * point multiplication and 10.6 s to check an ECDSA signature.
 *
 * mbedTLS's ecp.c (build-dillo.sh's patch, NUGGET_P256) hands P-256's
 * R = m*P and R = m*P + n*Q here, after its own checks of the scalar and
 * the points:
 *
 *  - a field element: 8 words of 32 bits, the least first, always reduced
 *    (0 <= a < p); a product reduced by the prime's own shape (NIST's,
 *    FIPS 186-4 D.2: its 16 words added and subtracted as 8, then folded)
 *  - points in Jacobian coordinates (X/Z^2, Y/Z^3), doubled with a = -3
 *    (dbl-2001-b), added in general (add-2007-bl)
 *  - m*P by 4-bit windows (a table of P..15P); m*P + n*Q both at once
 *    (Shamir's trick: one set of doublings for the two)
 *  - the 256-bit multiply and square in 68030 assembly where it's built
 *    for one (NUGP256_ASM: mkasm.py's nugp256_68k.S), else in C
 *
 * Not constant time (a window's index, a zero window skipped): a signature
 * checked is public; an ECDH key pair here is made for one connection and
 * thrown away -- its timing isn't something a server sees enough of.
 */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS	/* (the points' X, Y, Z) */
#include <stdint.h>
#include <string.h>
#include "mbedtls/ecp.h"
#include "mbedtls/bignum.h"

typedef uint32_t fe[8];

static const fe P = { 0xffffffff, 0xffffffff, 0xffffffff, 0, 0, 0, 1, 0xffffffff };

static int fe_geq_p(const uint32_t *a)
{
	for (int i = 7; i >= 0; i--)
		if (a[i] != P[i])
			return a[i] > P[i];
	return 1;
}

static void fe_sub_p(uint32_t *a)
{
	uint32_t b = 0;

	for (int i = 0; i < 8; i++) {
		uint64_t t = (uint64_t)a[i] - P[i] - b;
		a[i] = (uint32_t)t;
		b = (uint32_t)(t >> 32) & 1;
	}
}

static void fe_add(fe r, const fe a, const fe b)
{
	uint32_t c = 0;

	for (int i = 0; i < 8; i++) {
		uint64_t t = (uint64_t)a[i] + b[i] + c;
		r[i] = (uint32_t)t;
		c = (uint32_t)(t >> 32);
	}
	if (c || fe_geq_p(r))
		fe_sub_p(r);
}

static void fe_sub(fe r, const fe a, const fe b)
{
	uint32_t bw = 0, c = 0;

	for (int i = 0; i < 8; i++) {
		uint64_t t = (uint64_t)a[i] - b[i] - bw;
		r[i] = (uint32_t)t;
		bw = (uint32_t)(t >> 32) & 1;
	}
	if (bw)
		for (int i = 0; i < 8; i++) {
			uint64_t t = (uint64_t)r[i] + P[i] + c;
			r[i] = (uint32_t)t;
			c = (uint32_t)(t >> 32);
		}
}

/* the 16 words of a product, reduced mod p */
static void fe_reduce(fe r, const uint32_t *c)
{
	int64_t w[8], k;
	int i;

#define C(i) ((int64_t)c[i])
	w[0] = C(0) + C(8) + C(9) - C(11) - C(12) - C(13) - C(14);
	w[1] = C(1) + C(9) + C(10) - C(12) - C(13) - C(14) - C(15);
	w[2] = C(2) + C(10) + C(11) - C(13) - C(14) - C(15);
	w[3] = C(3) + 2 * C(11) + 2 * C(12) + C(13) - C(15) - C(8) - C(9);
	w[4] = C(4) + 2 * C(12) + 2 * C(13) + C(14) - C(9) - C(10);
	w[5] = C(5) + 2 * C(13) + 2 * C(14) + C(15) - C(10) - C(11);
	w[6] = C(6) + 3 * C(14) + 2 * C(15) + C(13) - C(8) - C(9);
	w[7] = C(7) + 3 * C(15) + C(8) - C(10) - C(11) - C(12) - C(13);
#undef C
	for (;;) {
		k = 0;
		for (i = 0; i < 8; i++) {
			w[i] += k;
			r[i] = (uint32_t)w[i];
			k = w[i] >> 32;		/* (a floor: gcc's >> keeps the sign) */
		}
		if (!k)
			break;
		/* k * 2^256 = k * (2^224 - 2^192 - 2^96 + 1) mod p */
		for (i = 0; i < 8; i++)
			w[i] = r[i];
		w[0] += k;
		w[3] -= k;
		w[6] -= k;
		w[7] += k;
	}
	if (fe_geq_p(r))
		fe_sub_p(r);
}

#ifdef NUGP256_ASM
void nugp256_mul16(uint32_t *c, const uint32_t *a, const uint32_t *b);	/* (nugp256_68k.S) */
void nugp256_sqr16(uint32_t *c, const uint32_t *a);
#else
static void nugp256_mul16(uint32_t *c, const uint32_t *a, const uint32_t *b)
{
	memset(c, 0, 16 * 4);
	for (int i = 0; i < 8; i++) {
		uint32_t k = 0;

		for (int j = 0; j < 8; j++) {
			uint64_t t = (uint64_t)a[i] * b[j] + c[i + j] + k;
			c[i + j] = (uint32_t)t;
			k = (uint32_t)(t >> 32);
		}
		c[i + 8] = k;
	}
}
#define nugp256_sqr16(c, a) nugp256_mul16(c, a, a)
#endif

static void fe_mul(fe r, const fe a, const fe b)
{
	uint32_t c[16];

	nugp256_mul16(c, a, b);
	fe_reduce(r, c);
}

static void fe_sqr(fe r, const fe a)
{
	uint32_t c[16];

	nugp256_sqr16(c, a);
	fe_reduce(r, c);
}

static int fe_zero(const fe a)
{
	uint32_t o = 0;

	for (int i = 0; i < 8; i++)
		o |= a[i];
	return !o;
}

/* a^(p-2) */
static void fe_inv(fe r, const fe a)
{
	static const fe E = { 0xfffffffd, 0xffffffff, 0xffffffff, 0, 0, 0, 1, 0xffffffff };
	fe x;
	int i, started = 0;

	memset(x, 0, sizeof x);
	x[0] = 1;
	for (i = 255; i >= 0; i--) {
		if (started)
			fe_sqr(x, x);
		if (E[i >> 5] >> (i & 31) & 1) {
			if (started)
				fe_mul(x, x, a);
			else
				memcpy(x, a, sizeof x), started = 1;
		}
	}
	memcpy(r, x, sizeof x);
}

typedef struct { fe X, Y, Z; } jp;	/* (Z 0: the point at infinity) */

static void jp_dbl(jp *r, const jp *p)
{
	fe delta, gamma, beta, alpha, t1, t2;

	if (fe_zero(p->Z)) {
		*r = *p;
		return;
	}
	fe_sqr(delta, p->Z);
	fe_sqr(gamma, p->Y);
	fe_mul(beta, p->X, gamma);
	fe_sub(t1, p->X, delta);
	fe_add(t2, p->X, delta);
	fe_mul(alpha, t1, t2);
	fe_add(t1, alpha, alpha);
	fe_add(alpha, alpha, t1);		/* 3 (X - delta)(X + delta) */
	fe_add(t2, p->Y, p->Z);			/* (Z3 first: it needs Y and Z) */
	fe_sqr(t2, t2);
	fe_sub(t2, t2, gamma);
	fe_sub(r->Z, t2, delta);
	fe_add(t1, beta, beta);
	fe_add(t1, t1, t1);			/* 4 beta */
	fe_sqr(r->X, alpha);
	fe_sub(r->X, r->X, t1);
	fe_sub(r->X, r->X, t1);			/* alpha^2 - 8 beta */
	fe_sub(t1, t1, r->X);
	fe_mul(t1, alpha, t1);
	fe_sqr(t2, gamma);
	fe_add(t2, t2, t2);
	fe_add(t2, t2, t2);
	fe_add(t2, t2, t2);			/* 8 gamma^2 */
	fe_sub(r->Y, t1, t2);
}

static void jp_add(jp *r, const jp *p, const jp *q)
{
	fe z1z1, z2z2, u1, u2, s1, s2, h, i, j, rr, v, t;

	if (fe_zero(p->Z)) {
		*r = *q;
		return;
	}
	if (fe_zero(q->Z)) {
		*r = *p;
		return;
	}
	fe_sqr(z1z1, p->Z);
	fe_sqr(z2z2, q->Z);
	fe_mul(u1, p->X, z2z2);
	fe_mul(u2, q->X, z1z1);
	fe_mul(s1, p->Y, q->Z);
	fe_mul(s1, s1, z2z2);
	fe_mul(s2, q->Y, p->Z);
	fe_mul(s2, s2, z1z1);
	fe_sub(h, u2, u1);
	fe_sub(rr, s2, s1);
	if (fe_zero(h)) {
		if (fe_zero(rr)) {
			jp_dbl(r, p);
			return;
		}
		memset(r, 0, sizeof *r);	/* P + -P */
		return;
	}
	fe_add(rr, rr, rr);
	fe_add(i, h, h);
	fe_sqr(i, i);
	fe_mul(j, h, i);
	fe_mul(v, u1, i);
	fe_add(t, p->Z, q->Z);			/* Z3 (before r's overwritten) */
	fe_sqr(t, t);
	fe_sub(t, t, z1z1);
	fe_sub(t, t, z2z2);
	fe_mul(r->Z, t, h);
	fe_sqr(r->X, rr);
	fe_sub(r->X, r->X, j);
	fe_sub(r->X, r->X, v);
	fe_sub(r->X, r->X, v);
	fe_sub(t, v, r->X);
	fe_mul(t, rr, t);
	fe_mul(s1, s1, j);
	fe_add(s1, s1, s1);
	fe_sub(r->Y, t, s1);
}

/* (1..15)P */
static void jp_table(jp T[16], const jp *p)
{
	memset(&T[0], 0, sizeof T[0]);
	T[1] = *p;
	jp_dbl(&T[2], p);
	for (int i = 3; i < 16; i++)
		jp_add(&T[i], &T[i - 1], p);
}

static int nib(const unsigned char k[32], int i)	/* (i: 0 the top nibble) */
{
	return i & 1 ? k[i >> 1] & 15 : k[i >> 1] >> 4;
}

/* ---- to and from mbedTLS ---- */

static void fe_from_bytes(fe r, const unsigned char b[32])
{
	for (int i = 0; i < 8; i++)
		r[i] = (uint32_t)b[31 - 4 * i] | (uint32_t)b[30 - 4 * i] << 8 |
		       (uint32_t)b[29 - 4 * i] << 16 | (uint32_t)b[28 - 4 * i] << 24;
}

static void fe_to_bytes(unsigned char b[32], const fe a)
{
	for (int i = 0; i < 8; i++) {
		b[31 - 4 * i] = (unsigned char)a[i];
		b[30 - 4 * i] = (unsigned char)(a[i] >> 8);
		b[29 - 4 * i] = (unsigned char)(a[i] >> 16);
		b[28 - 4 * i] = (unsigned char)(a[i] >> 24);
	}
}

static int from_point(jp *r, const mbedtls_ecp_point *p)
{
	unsigned char b[32];

	memset(r, 0, sizeof *r);
	if (mbedtls_mpi_cmp_int(&p->Z, 0) == 0)
		return 0;			/* (infinity) */
	if (mbedtls_mpi_write_binary(&p->X, b, 32))
		return -1;
	fe_from_bytes(r->X, b);
	if (mbedtls_mpi_write_binary(&p->Y, b, 32))
		return -1;
	fe_from_bytes(r->Y, b);
	r->Z[0] = 1;
	if (mbedtls_mpi_cmp_int(&p->Z, 1) != 0)
		return -1;			/* (mbedTLS's points here: affine) */
	return 0;
}

static int to_point(mbedtls_ecp_point *R, const jp *p)
{
	unsigned char b[32];
	fe zi, zi2, x, y;
	int ret;

	if (fe_zero(p->Z))
		return mbedtls_ecp_set_zero(R);
	fe_inv(zi, p->Z);
	fe_sqr(zi2, zi);
	fe_mul(x, p->X, zi2);
	fe_mul(zi2, zi2, zi);
	fe_mul(y, p->Y, zi2);
	fe_to_bytes(b, x);
	if ((ret = mbedtls_mpi_read_binary(&R->X, b, 32)))
		return ret;
	fe_to_bytes(b, y);
	if ((ret = mbedtls_mpi_read_binary(&R->Y, b, 32)))
		return ret;
	return mbedtls_mpi_lset(&R->Z, 1);
}

/* R = m*P; 1 if it's not ours to do (mbedTLS's own does it) */
int nugp256_mul(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *Pt)
{
	unsigned char k[32];
	jp T[16], acc, p;
	int i, started = 0;

	if (mbedtls_mpi_write_binary(m, k, 32) || from_point(&p, Pt))
		return 1;
	jp_table(T, &p);
	memset(&acc, 0, sizeof acc);
	for (i = 0; i < 64; i++) {
		int n = nib(k, i);

		if (started) {
			jp_dbl(&acc, &acc);
			jp_dbl(&acc, &acc);
			jp_dbl(&acc, &acc);
			jp_dbl(&acc, &acc);
		}
		if (n) {
			jp_add(&acc, &acc, &T[n]);
			started = 1;
		}
	}
	return to_point(R, &acc);
}

/* R = m*P + n*Q; 1 if it's not ours to do */
int nugp256_muladd(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *Pt,
		   const mbedtls_mpi *n, const mbedtls_ecp_point *Qt)
{
	unsigned char km[32], kn[32];
	jp TP[16], TQ[16], acc, p, q;
	int i, started = 0;

	if (mbedtls_mpi_write_binary(m, km, 32) || mbedtls_mpi_write_binary(n, kn, 32) ||
	    from_point(&p, Pt) || from_point(&q, Qt))
		return 1;
	jp_table(TP, &p);
	jp_table(TQ, &q);
	memset(&acc, 0, sizeof acc);
	for (i = 0; i < 64; i++) {
		int a = nib(km, i), b = nib(kn, i);

		if (started) {
			jp_dbl(&acc, &acc);
			jp_dbl(&acc, &acc);
			jp_dbl(&acc, &acc);
			jp_dbl(&acc, &acc);
		}
		if (a) {
			jp_add(&acc, &acc, &TP[a]);
			started = 1;
		}
		if (b) {
			jp_add(&acc, &acc, &TQ[b]);
			started = 1;
		}
	}
	return to_point(R, &acc);
}
