/*
 * nugecp.h: a NIST prime curve's arithmetic for mbedTLS, quick on a 68030
 * -- Nugget Linux's, included by a curve's own file (nugp256.c,
 * nugp384.c), which first defines:
 *
 *   NL          the field's words (32 bits): 8, 12
 *   NAME(x)     its functions' names (nugp256_##x)
 *   P[NL]       the prime, its words the least first
 *   PM2[NL]     the prime less 2 (an inverse: a^(p-2))
 *   MULW, SQRW  the 2NL-word product and square: 68030 assembly where it's
 *               built for one (mkasm.py), else this file's C
 *
 * and after it, fe_reduce(r, c): the 2NL words of a product reduced mod p
 * by the prime's own shape (NIST's, FIPS 186-4 D.2), with fe_geq_p and
 * fe_sub_p from here.
 *
 *  - a field element: NL words, always reduced (0 <= a < p)
 *  - points in Jacobian coordinates (X/Z^2, Y/Z^3), doubled with a = -3
 *    (dbl-2001-b), added in general (add-2007-bl)
 *  - m*P by 4-bit windows (a table of P..15P); m*P + n*Q both at once
 *    (Shamir's trick: one set of doublings for the two)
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

#define NB	(4 * NL)		/* (its bytes) */

typedef uint32_t fe[NL];

static int fe_geq_p(const uint32_t *a)
{
	for (int i = NL - 1; i >= 0; i--)
		if (a[i] != P[i])
			return a[i] > P[i];
	return 1;
}

static void fe_sub_p(uint32_t *a)
{
	uint32_t b = 0;

	for (int i = 0; i < NL; i++) {
		uint64_t t = (uint64_t)a[i] - P[i] - b;
		a[i] = (uint32_t)t;
		b = (uint32_t)(t >> 32) & 1;
	}
}

static void fe_add(fe r, const fe a, const fe b)
{
	uint32_t c = 0;

	for (int i = 0; i < NL; i++) {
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

	for (int i = 0; i < NL; i++) {
		uint64_t t = (uint64_t)a[i] - b[i] - bw;
		r[i] = (uint32_t)t;
		bw = (uint32_t)(t >> 32) & 1;
	}
	if (bw)
		for (int i = 0; i < NL; i++) {
			uint64_t t = (uint64_t)r[i] + P[i] + c;
			r[i] = (uint32_t)t;
			c = (uint32_t)(t >> 32);
		}
}

static void fe_reduce(fe r, const uint32_t *c);	/* (the curve's file's) */

#ifdef MULW
void MULW(uint32_t *c, const uint32_t *a, const uint32_t *b);	/* (mkasm.py's) */
void SQRW(uint32_t *c, const uint32_t *a);
#else
static void mulw_c(uint32_t *c, const uint32_t *a, const uint32_t *b)
{
	memset(c, 0, 2 * NB);
	for (int i = 0; i < NL; i++) {
		uint32_t k = 0;

		for (int j = 0; j < NL; j++) {
			uint64_t t = (uint64_t)a[i] * b[j] + c[i + j] + k;
			c[i + j] = (uint32_t)t;
			k = (uint32_t)(t >> 32);
		}
		c[i + NL] = k;
	}
}
#define MULW(c, a, b) mulw_c(c, a, b)
#define SQRW(c, a) mulw_c(c, a, a)
#endif

static void fe_mul(fe r, const fe a, const fe b)
{
	uint32_t c[2 * NL];

	MULW(c, a, b);
	fe_reduce(r, c);
}

static void fe_sqr(fe r, const fe a)
{
	uint32_t c[2 * NL];

	SQRW(c, a);
	fe_reduce(r, c);
}

static int fe_zero(const fe a)
{
	uint32_t o = 0;

	for (int i = 0; i < NL; i++)
		o |= a[i];
	return !o;
}

/* a^(p-2) */
static void fe_inv(fe r, const fe a)
{
	fe x;
	int i, started = 0;

	memset(x, 0, sizeof x);
	for (i = 32 * NL - 1; i >= 0; i--) {
		if (started)
			fe_sqr(x, x);
		if (PM2[i >> 5] >> (i & 31) & 1) {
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

static int nib(const unsigned char k[NB], int i)	/* (i: 0 the top nibble) */
{
	return i & 1 ? k[i >> 1] & 15 : k[i >> 1] >> 4;
}

/* ---- to and from mbedTLS ---- */

static void fe_from_bytes(fe r, const unsigned char *b)
{
	for (int i = 0; i < NL; i++)
		r[i] = (uint32_t)b[NB - 1 - 4 * i] | (uint32_t)b[NB - 2 - 4 * i] << 8 |
		       (uint32_t)b[NB - 3 - 4 * i] << 16 | (uint32_t)b[NB - 4 - 4 * i] << 24;
}

static void fe_to_bytes(unsigned char *b, const fe a)
{
	for (int i = 0; i < NL; i++) {
		b[NB - 1 - 4 * i] = (unsigned char)a[i];
		b[NB - 2 - 4 * i] = (unsigned char)(a[i] >> 8);
		b[NB - 3 - 4 * i] = (unsigned char)(a[i] >> 16);
		b[NB - 4 - 4 * i] = (unsigned char)(a[i] >> 24);
	}
}

static int from_point(jp *r, const mbedtls_ecp_point *p)
{
	unsigned char b[NB];

	memset(r, 0, sizeof *r);
	if (mbedtls_mpi_cmp_int(&p->Z, 0) == 0)
		return 0;			/* (infinity) */
	if (mbedtls_mpi_cmp_int(&p->Z, 1) != 0)
		return -1;			/* (mbedTLS's points here: affine) */
	if (mbedtls_mpi_write_binary(&p->X, b, NB))
		return -1;
	fe_from_bytes(r->X, b);
	if (mbedtls_mpi_write_binary(&p->Y, b, NB))
		return -1;
	fe_from_bytes(r->Y, b);
	r->Z[0] = 1;
	return 0;
}

static int to_point(mbedtls_ecp_point *R, const jp *p)
{
	unsigned char b[NB];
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
	if ((ret = mbedtls_mpi_read_binary(&R->X, b, NB)))
		return ret;
	fe_to_bytes(b, y);
	if ((ret = mbedtls_mpi_read_binary(&R->Y, b, NB)))
		return ret;
	return mbedtls_mpi_lset(&R->Z, 1);
}

/* R = m*P; 1 if it's not ours to do (mbedTLS's own does it) */
int NAME(mul)(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *Pt)
{
	unsigned char k[NB];
	jp T[16], acc, p;
	int i, started = 0;

	if (mbedtls_mpi_write_binary(m, k, NB) || from_point(&p, Pt))
		return 1;
	jp_table(T, &p);
	memset(&acc, 0, sizeof acc);
	for (i = 0; i < 2 * NB; i++) {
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
int NAME(muladd)(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *Pt,
		 const mbedtls_mpi *n, const mbedtls_ecp_point *Qt)
{
	unsigned char km[NB], kn[NB];
	jp TP[16], TQ[16], acc, p, q;
	int i, started = 0;

	if (mbedtls_mpi_write_binary(m, km, NB) || mbedtls_mpi_write_binary(n, kn, NB) ||
	    from_point(&p, Pt) || from_point(&q, Qt))
		return 1;
	jp_table(TP, &p);
	jp_table(TQ, &q);
	memset(&acc, 0, sizeof acc);
	for (i = 0; i < 2 * NB; i++) {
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
