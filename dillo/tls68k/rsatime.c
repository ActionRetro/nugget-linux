/* rsatime: each signature of a chain (/root/chain/c1..c4.pem) checked by
 * its issuer's key on its own -- how long an RSA check takes here */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS
#include <stdio.h>
#include <time.h>
#include "mbedtls/x509_crt.h"
#include "mbedtls/md.h"

static long ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

int main(void)
{
	mbedtls_x509_crt c[4];
	unsigned char h[64];
	char f[64];

	setvbuf(stdout, 0, _IONBF, 0);
	for (int i = 0; i < 4; i++) {
		mbedtls_x509_crt_init(&c[i]);
		snprintf(f, sizeof f, "/root/chain/c%d.pem", i + 1);
		mbedtls_x509_crt_parse_file(&c[i], f);
	}
	printf("start\n");
	for (int i = 0; i < 3; i++) {
		const mbedtls_md_info_t *md = mbedtls_md_info_from_type(c[i].sig_md);
		long t = ms();
		mbedtls_md(md, c[i].tbs.p, c[i].tbs.len, h);
		long t1 = ms();
		int r = mbedtls_pk_verify(&c[i + 1].pk, c[i].sig_md, h, mbedtls_md_get_size(md),
					  c[i].sig.p, c[i].sig.len);
		printf("c%d by c%d (%d-bit key): hash %ld ms, verify %ld ms (%d)\n", i + 1, i + 2,
		       (int)mbedtls_pk_get_bitlen(&c[i + 1].pk), t1 - t, ms() - t1, r);
	}
	printf("done\n");
	return 0;
}
