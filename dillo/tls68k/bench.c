/* bench: nugp256.c's P-256 timed on the machine, against mbedTLS's own --
 * a point multiplied (ECDH's secret) and an ECDSA signature checked's
 * m*G + n*Q; and its results compared with mbedTLS's as they go */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS
#include <stdio.h>
#include <time.h>
#include "mbedtls/ecp.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"

int nugp256_mul(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *P);
int nugp256_muladd(mbedtls_ecp_point *R, const mbedtls_mpi *m, const mbedtls_ecp_point *P,
		   const mbedtls_mpi *n, const mbedtls_ecp_point *Q);

/* (integers: MAME's SE/30 runs without its FPU here, the kernel's FPU
 * emulation's doubles came out wrong -- nan) */
static long ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

int main(void)
{
	mbedtls_entropy_context e;
	mbedtls_ctr_drbg_context drbg;
	mbedtls_ecp_group g;
	mbedtls_ecp_point P, R1, R2;
	mbedtls_mpi m, n, k;
	long t;

	setvbuf(stdout, 0, _IONBF, 0);
	mbedtls_entropy_init(&e);
	mbedtls_ctr_drbg_init(&drbg);
	mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &e, (const unsigned char *)"b", 1);
	mbedtls_ecp_group_init(&g);
	mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_SECP256R1);
	mbedtls_ecp_point_init(&P); mbedtls_ecp_point_init(&R1); mbedtls_ecp_point_init(&R2);
	mbedtls_mpi_init(&m); mbedtls_mpi_init(&n); mbedtls_mpi_init(&k);
	mbedtls_ecp_gen_privkey(&g, &m, mbedtls_ctr_drbg_random, &drbg);
	mbedtls_ecp_gen_privkey(&g, &n, mbedtls_ctr_drbg_random, &drbg);
	mbedtls_ecp_gen_privkey(&g, &k, mbedtls_ctr_drbg_random, &drbg);
	mbedtls_ecp_mul(&g, &P, &k, &g.G, mbedtls_ctr_drbg_random, &drbg);
	printf("start\n");
	for (int r = 0; r < 3; r++) {
		t = ms();
		nugp256_mul(&R2, &m, &P);
		printf("nug m*P: %ld ms\n", ms() - t);
		t = ms();
		nugp256_muladd(&R2, &m, &g.G, &n, &P);
		printf("nug m*G+n*Q: %ld ms\n", ms() - t);
	}
	t = ms();
	nugp256_mul(&R2, &m, &P);
	t = ms();
	mbedtls_ecp_mul(&g, &R1, &m, &P, mbedtls_ctr_drbg_random, &drbg);
	printf("mbedTLS m*P: %ld ms, %s\n", ms() - t, mbedtls_ecp_point_cmp(&R1, &R2) ? "DIFFERENT" : "same");
	t = ms();
	nugp256_muladd(&R2, &m, &g.G, &n, &P);
	printf("nug m*G+n*Q: %ld ms\n", ms() - t);
	t = ms();
	mbedtls_ecp_muladd(&g, &R1, &m, &g.G, &n, &P);
	printf("mbedTLS m*G+n*Q: %ld ms, %s\n", ms() - t, mbedtls_ecp_point_cmp(&R1, &R2) ? "DIFFERENT" : "same");
	printf("done\n");
	return 0;
}
