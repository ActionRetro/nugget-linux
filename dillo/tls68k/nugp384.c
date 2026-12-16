/*
 * nugp384.c: NIST P-384 (secp384r1) for mbedTLS, quick on a 68030 --
 * Nugget Linux's: many sites' intermediate certificates are signed with
 * it, and mbedTLS's own took 23 s to check one such signature.
 *
 * mbedTLS's ecp.c (mbedtls-nugget.patch, NUGGET_ECP) hands P-384's R = m*P
 * and R = m*P + n*Q here, after its own checks. The arithmetic: nugecp.h's;
 * this, the prime (2^384 - 2^128 - 2^96 + 2^32 - 1) and its reduction
 * (FIPS 186-4 D.2.4: a product's 24 words added and subtracted as 12,
 * then folded); the 384-bit multiply and square in 68030 assembly where
 * it's built for one (NUGECP_ASM: mkasm.py's).
 */
#include <stdint.h>

#define NL	12
#define NAME(x)	nugp384_##x

static const uint32_t P[NL] = {
	0xffffffff, 0, 0, 0xffffffff, 0xfffffffe, 0xffffffff,
	0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff
};
static const uint32_t PM2[NL] = {
	0xfffffffd, 0, 0, 0xffffffff, 0xfffffffe, 0xffffffff,
	0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff
};

#ifdef NUGECP_ASM
#define MULW	nugp384_mul24
#define SQRW	nugp384_sqr24
#endif

#include "nugecp.h"

/*
 * the 24 words of a product, reduced mod p: FIPS 186-4 D.2.4's
 *   s1 + 2 s2 + s3 + s4 + s5 + s6 + s7 - d1 - d2 - d3,
 * each word's sum written out (by a script from the standard's table:
 * s1 = (c11..c0), s2 = (0,0,0,0,0,c23,c22,c21,0,0,0,0), s3 = (c23..c12),
 * s4 = (c20..c12,c23,c22,c21), s5 = (c19..c12,c20,0,c23,0),
 * s6 = (0,0,0,0,c23,c22,c21,c20,0,0,0,0), s7 = (0,0,0,0,0,0,c23,c22,c21,0,0,c20),
 * d1 = (c22..c12,c23), d2 = (0,0,0,0,0,0,0,c23,c22,c21,c20,0),
 * d3 = (0,0,0,0,0,0,0,c23,c23,0,0,0), the most significant word first)
 */
static void fe_reduce(fe r, const uint32_t *c)
{
	int64_t w[12], k;
	int i;

#define C(i) ((int64_t)c[i])
	w[0] = C(0) + C(12) + C(20) + C(21) - C(23);
	w[1] = C(1) - C(12) + C(13) - C(20) + C(22) + C(23);
	w[2] = C(2) - C(13) + C(14) - C(21) + C(23);
	w[3] = C(3) + C(12) - C(14) + C(15) + C(20) + C(21) - C(22) - C(23);
	w[4] = C(4) + C(12) + C(13) - C(15) + C(16) + C(20) + 2 * C(21) + C(22) - 2 * C(23);
	w[5] = C(5) + C(13) + C(14) - C(16) + C(17) + C(21) + 2 * C(22) + C(23);
	w[6] = C(6) + C(14) + C(15) - C(17) + C(18) + C(22) + 2 * C(23);
	w[7] = C(7) + C(15) + C(16) - C(18) + C(19) + C(23);
	w[8] = C(8) + C(16) + C(17) - C(19) + C(20);
	w[9] = C(9) + C(17) + C(18) - C(20) + C(21);
	w[10] = C(10) + C(18) + C(19) - C(21) + C(22);
	w[11] = C(11) + C(19) + C(20) - C(22) + C(23);
#undef C
	for (;;) {
		k = 0;
		for (i = 0; i < 12; i++) {
			w[i] += k;
			r[i] = (uint32_t)w[i];
			k = w[i] >> 32;		/* (a floor: gcc's >> keeps the sign) */
		}
		if (!k)
			break;
		/* k * 2^384 = k * (2^128 + 2^96 - 2^32 + 1) mod p */
		for (i = 0; i < 12; i++)
			w[i] = r[i];
		w[0] += k;
		w[1] -= k;
		w[3] += k;
		w[4] += k;
	}
	while (fe_geq_p(r))
		fe_sub_p(r);
}
