/* test: nugp256.c against mbedTLS's own P-256 (an unpatched library):
 * m*G, m*P, m*G + n*Q for random m, n, P, Q, and the edges (1, n-1, the
 * order's multiples) -- each result compared */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "mbedtls/ecp.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"

int nugp256_mul(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *P);
int nugp256_muladd(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *P,
		   const mbedtls_mpi *n, const mbedtls_ecp_point *Q);

static mbedtls_ctr_drbg_context drbg;
static int bad;

static void same(const char *what, int i, const mbedtls_ecp_point *a, const mbedtls_ecp_point *b)
{
	if (mbedtls_ecp_point_cmp(a, b)) {
		printf("DIFFERENT: %s #%d\n", what, i);
		bad++;
	}
}

int main(int argc, char **argv)
{
	mbedtls_entropy_context e;
	mbedtls_ecp_group g;
	mbedtls_ecp_point P, Q, R1, R2;
	mbedtls_mpi m, n, k;
	int N = argc > 1 ? atoi(argv[1]) : 50;

	setvbuf(stdout, 0, _IONBF, 0);
	mbedtls_entropy_init(&e);
	mbedtls_ctr_drbg_init(&drbg);
	mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &e, (const unsigned char *)"t", 1);
	mbedtls_ecp_group_init(&g);
	mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_SECP256R1);
	mbedtls_ecp_point_init(&P); mbedtls_ecp_point_init(&Q);
	mbedtls_ecp_point_init(&R1); mbedtls_ecp_point_init(&R2);
	mbedtls_mpi_init(&m); mbedtls_mpi_init(&n); mbedtls_mpi_init(&k);
	for (int i = 0; i < N; i++) {
		mbedtls_ecp_gen_privkey(&g, &m, mbedtls_ctr_drbg_random, &drbg);
		mbedtls_ecp_gen_privkey(&g, &n, mbedtls_ctr_drbg_random, &drbg);
		mbedtls_ecp_gen_privkey(&g, &k, mbedtls_ctr_drbg_random, &drbg);
		if (i == 0) mbedtls_mpi_lset(&m, 1);
		if (i == 1) { mbedtls_mpi_copy(&m, &g.N); mbedtls_mpi_sub_int(&m, &m, 1); }
		if (i == 2) mbedtls_mpi_lset(&m, 2);
		if (i == 3) mbedtls_mpi_lset(&m, 15);
		/* m*G */
		mbedtls_ecp_mul(&g, &R1, &m, &g.G, mbedtls_ctr_drbg_random, &drbg);
		if (nugp256_mul(&R2, &m, &g.G)) { printf("refused mul #%d\n", i); bad++; }
		same("m*G", i, &R1, &R2);
		/* m*P, P = k*G */
		mbedtls_ecp_mul(&g, &P, &k, &g.G, mbedtls_ctr_drbg_random, &drbg);
		mbedtls_ecp_mul(&g, &R1, &m, &P, mbedtls_ctr_drbg_random, &drbg);
		nugp256_mul(&R2, &m, &P);
		same("m*P", i, &R1, &R2);
		/* m*G + n*Q, Q = P (and n*Q = -m*G once: infinity) */
		if (i == 4) {
			mbedtls_mpi_lset(&k, 1);
			mbedtls_ecp_copy(&P, &g.G);
			mbedtls_mpi_copy(&n, &g.N);
			mbedtls_mpi_sub_mpi(&n, &n, &m);
		}
		mbedtls_ecp_muladd(&g, &R1, &m, &g.G, &n, &P);
		nugp256_muladd(&R2, &m, &g.G, &n, &P);
		same("m*G+n*Q", i, &R1, &R2);
	}
	printf("%d tests, %d different\n", N, bad);
	return bad != 0;
}
