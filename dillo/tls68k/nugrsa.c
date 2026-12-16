/*
 * nugrsa.c: RSA's public operation (a signature checked, a key exchange's
 * secret encrypted) for mbedTLS, quick on a 68030 -- Nugget Linux's.
 *
 * mbedTLS's own spent most of its time on R^2 mod N, Montgomery's constant:
 * 1 shifted 2 * 32n bits and divided by N (its general division, a limb at
 * a time through its allocating bignums), for each key -- a certificate's
 * key is used once. A 4096-bit signature took 9 s, a 2048-bit 2.8 s.
 * Here (mbedtls-nugget.patch hands mbedtls_rsa_public over: NUGGET_RSA):
 *
 *  - R^2 mod N by a long division of our own (r2_mod: the modulus's top
 *    bit set, so already normalized -- n^2 multiplications)
 *  - x^E by squarings and multiplications (E 65537: 16 and 1), in
 *    Montgomery form, through mbedTLS's montmul (its 68020 assembly)
 *
 * Public values only: nothing here needs to be constant time.
 */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS
#include <string.h>
#include <stdlib.h>
#include "mbedtls/rsa.h"
#include "mbedtls/bignum.h"
#include "bignum_core.h"	/* (mbedTLS's library's own) */

#define MAXL	128		/* (4096 bits) */

typedef mbedtls_mpi_uint limb;
#if defined(MBEDTLS_HAVE_INT64) || (defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 8)
typedef unsigned __int128 dlimb;	/* (a 64-bit host: its tests) */
#else
typedef unsigned long long dlimb;
#endif
#define LB	(8 * (int)sizeof(limb))

/*
 * V = R^2 mod N = 2^(2 LB n) mod N, by long division (Knuth's algorithm D,
 * the remainder only): N's top bit set, so N's already normalized; the
 * dividend a 1 and 2n zero limbs. n + 1 quotient digits, each a multiply
 * and subtract of N -- some n^2 multiplications, where a dozen Montgomery
 * squarings were 24 n^2.
 */
static void r2_mod(limb *V, const limb *N, size_t n, limb *u)	/* (u: 2n + 1 limbs) */
{
	limb v1 = N[n - 1], v2 = n > 1 ? N[n - 2] : 0;
	long j;

	memset(u, 0, (2 * n + 1) * sizeof(limb));
	u[2 * n] = 1;
	for (j = (long)n; j >= 0; j--) {
		dlimb num = (dlimb)u[j + n] << LB | u[j + n - 1];
		dlimb qhat = num / v1, rhat = num % v1;
		limb k, b;
		size_t i;

		while (qhat >> LB || (n > 1 && qhat * v2 > (rhat << LB | u[j + n - 2]))) {
			qhat--;
			rhat += v1;
			if (rhat >> LB)
				break;
		}
		/* u[j .. j+n] -= qhat * N */
		k = 0, b = 0;
		for (i = 0; i < n; i++) {
			dlimb p = qhat * N[i] + k;
			limb lo = (limb)p, t;

			k = (limb)(p >> LB);
			t = u[i + j] - lo - b;
			b = (u[i + j] < lo) || (u[i + j] - lo < b);
			u[i + j] = t;
		}
		{
			limb t = u[j + n] - k - b;

			b = (u[j + n] < k) || (u[j + n] - k < b);
			u[j + n] = t;
		}
		if (b) {		/* (qhat one too big: N added back) */
			limb c = 0;

			for (i = 0; i < n; i++) {
				dlimb s2 = (dlimb)u[i + j] + N[i] + c;
				u[i + j] = (limb)s2;
				c = (limb)(s2 >> LB);
			}
			u[j + n] += c;
		}
	}
	memcpy(V, u, n * sizeof(limb));
}

/* output = input^E mod N; 1 if it's not ours to do (mbedTLS's own does it) */
int nugrsa_public(mbedtls_rsa_context *ctx, const unsigned char *input, unsigned char *output)
{
	size_t nb = mbedtls_mpi_size(&ctx->N), n = (nb + sizeof(limb) - 1) / sizeof(limb);
	size_t eb = mbedtls_mpi_bitlen(&ctx->E);
	limb N[MAXL], X[MAXL], A[MAXL], Y[MAXL], V[MAXL], one[MAXL], T[2 * MAXL + 1], mm;
	int i;

	if (n == 0 || n > MAXL || eb == 0 || eb > 64 || nb != ctx->len)
		return 1;
	if (mbedtls_mpi_write_binary(&ctx->N, (unsigned char *)T, nb) ||
	    mbedtls_mpi_core_read_be(N, n, (const unsigned char *)T, nb))
		return 1;
	if (!(N[n - 1] >> (8 * sizeof(limb) - 1)) || !(N[0] & 1))
		return 1;		/* (its top bit clear, or even: mbedTLS's own) */
	if (mbedtls_mpi_core_read_be(X, n, input, ctx->len))
		return 1;
	if (!mbedtls_mpi_core_sub(T, X, N, n))
		return 1;		/* (input >= N: mbedTLS's own says so) */
	mm = mbedtls_mpi_core_montmul_init(N);

	r2_mod(V, N, n, T);		/* (R^2 mod N) */
	/* A = X in Montgomery form; Y = A^E */
	mbedtls_mpi_core_montmul(A, X, V, n, N, n, mm, T);
	memcpy(Y, A, n * sizeof(limb));
	for (i = (int)eb - 2; i >= 0; i--) {
		mbedtls_mpi_core_montmul(V, Y, Y, n, N, n, mm, T);
		if (mbedtls_mpi_get_bit(&ctx->E, i))
			mbedtls_mpi_core_montmul(Y, V, A, n, N, n, mm, T);
		else
			memcpy(Y, V, n * sizeof(limb));
	}
	/* out of Montgomery form: times 1 */
	memset(one, 0, n * sizeof(limb));
	one[0] = 1;
	mbedtls_mpi_core_montmul(V, Y, one, n, N, n, mm, T);
	return mbedtls_mpi_core_write_be(V, n, output, ctx->len) ? 1 : 0;
}
