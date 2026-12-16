/* tlstime: what a TLS handshake's public-key steps cost here, one each */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "mbedtls/ecdh.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/rsa.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"

static long ms(void)	/* (integers: MAME's no-FPU builds get doubles wrong) */
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static mbedtls_ctr_drbg_context drbg;

static void ecdh(mbedtls_ecp_group_id id, const char *name)
{
	mbedtls_ecdh_context a, b;
	unsigned char buf[200];
	size_t n;
	long t = ms();

	mbedtls_ecdh_init(&a);
	mbedtls_ecdh_init(&b);
	mbedtls_ecdh_setup(&a, id);
	mbedtls_ecdh_setup(&b, id);
	mbedtls_ecdh_make_params(&a, &n, buf, sizeof buf, mbedtls_ctr_drbg_random, &drbg);
	long t1 = ms();
	mbedtls_ecdh_read_params(&b, &(const unsigned char *){ buf }, buf + n);
	mbedtls_ecdh_make_public(&b, &n, buf, sizeof buf, mbedtls_ctr_drbg_random, &drbg);
	mbedtls_ecdh_read_public(&a, buf, n);
	long t2 = ms();
	mbedtls_ecdh_calc_secret(&a, &n, buf, sizeof buf, mbedtls_ctr_drbg_random, &drbg);
	printf("ECDH %s: keygen %ld ms, (peer) %ld ms, secret %ld ms\n", name, t1 - t, t2 - t1, ms() - t2);
}

static void ecdsa(mbedtls_ecp_group_id id, const char *name)
{
	mbedtls_ecdsa_context k;
	unsigned char h[32] = { 1 }, sig[200];
	size_t n;

	mbedtls_ecdsa_init(&k);
	long t = ms();
	mbedtls_ecdsa_genkey(&k, id, mbedtls_ctr_drbg_random, &drbg);
	long t1 = ms();
	mbedtls_ecdsa_write_signature(&k, MBEDTLS_MD_SHA256, h, 32, sig, sizeof sig, &n, mbedtls_ctr_drbg_random, &drbg);
	long t2 = ms();
	int r = mbedtls_ecdsa_read_signature(&k, h, 32, sig, n);
	printf("ECDSA %s: genkey %ld ms, sign %ld ms, verify %ld ms (%d)\n", name, t1 - t, t2 - t1, ms() - t2, r);
}

int main(int argc, char **argv)
{
	mbedtls_entropy_context e;

	setvbuf(stdout, 0, _IONBF, 0);
	mbedtls_entropy_init(&e);
	mbedtls_ctr_drbg_init(&drbg);
	mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &e, (const unsigned char *)"t", 1);
	printf("start\n");
	ecdh(MBEDTLS_ECP_DP_CURVE25519, "X25519");
	ecdh(MBEDTLS_ECP_DP_SECP256R1, "P-256");
	ecdsa(MBEDTLS_ECP_DP_SECP256R1, "P-256");
	ecdsa(MBEDTLS_ECP_DP_SECP384R1, "P-384");
	printf("done\n");
	return 0;
}
