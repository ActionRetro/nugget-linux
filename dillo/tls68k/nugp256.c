/*
 * nugp256.c: NIST P-256 (secp256r1) for mbedTLS, quick on a 68030 --
 * Nugget Linux's, for Dillo's HTTPS on the SE/30, where mbedTLS's own
 * (its bignums: general, constant time, allocating) took 6.8 s for a
 * point multiplication and 10.6 s to check an ECDSA signature.
 *
 * mbedTLS's ecp.c (mbedtls-nugget.patch, NUGGET_ECP) hands P-256's R = m*P
 * and R = m*P + n*Q here, after its own checks of the scalar and the
 * points. The arithmetic: nugecp.h's; this, the prime and its reduction
 * (FIPS 186-4 D.2.3: a product's 16 words added and subtracted as 8, then
 * folded); the 256-bit multiply and square in 68030 assembly where it's
 * built for one (NUGECP_ASM: mkasm.py's).
 */
#include <stdint.h>

#define NL	8
#define NAME(x)	nugp256_##x

static const uint32_t P[NL] = { 0xffffffff, 0xffffffff, 0xffffffff, 0, 0, 0, 1, 0xffffffff };
static const uint32_t PM2[NL] = { 0xfffffffd, 0xffffffff, 0xffffffff, 0, 0, 0, 1, 0xffffffff };

#ifdef NUGECP_ASM
#define MULW	nugp256_mul16
#define SQRW	nugp256_sqr16
#endif

#include "nugecp.h"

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

