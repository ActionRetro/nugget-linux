/* rsatest: nugrsa.c against mbedTLS's own RSA public operation (an
 * unpatched library): keys of 1024, 2048, 3072 and 4096 bits, random
 * inputs below N, e 3 and 65537 */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "mbedtls/rsa.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"

int nugrsa_public(mbedtls_rsa_context *ctx, const unsigned char *input, unsigned char *output);

int main(void)
{
	mbedtls_entropy_context e;
	mbedtls_ctr_drbg_context drbg;
	static const int bits[] = { 1024, 2048, 3072, 4096 }, exps[] = { 65537, 3 };
	unsigned char in[512], a[512], b[512];
	int bad = 0, tests = 0;

	mbedtls_entropy_init(&e);
	mbedtls_ctr_drbg_init(&drbg);
	mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &e, (const unsigned char *)"r", 1);
	for (int k = 0; k < 4; k++)
		for (int x = 0; x < 2; x++) {
			mbedtls_rsa_context r;

			mbedtls_rsa_init(&r);
			mbedtls_rsa_gen_key(&r, mbedtls_ctr_drbg_random, &drbg, bits[k], exps[x]);
			for (int i = 0; i < (getenv("FEW") ? 4 : 20); i++) {
				mbedtls_ctr_drbg_random(&drbg, in, r.len);
				in[0] &= 0x7f;		/* (below N: its top bit's set) */
				if (i == 0) { memset(in, 0, r.len); in[r.len - 1] = 1; }
				if (i == 1) memset(in, 0, r.len);
				mbedtls_rsa_public(&r, in, a);
				int ret = nugrsa_public(&r, in, b);
				tests++;
				if (ret || memcmp(a, b, r.len)) {
					printf("DIFFERENT: %d bits, e %d, #%d (ret %d)\n", bits[k], exps[x], i, ret);
					bad++;
				}
			}
			mbedtls_rsa_free(&r);
		}
	printf("%d tests, %d different\n", tests, bad);
	return bad != 0;
}
