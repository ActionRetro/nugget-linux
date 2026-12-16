/* certtime: what Dillo's first HTTPS connection costs before a byte's sent
 * -- the CA directory loaded (as Tls_load_certificates), a site's chain
 * (/root/chain/c*.pem) parsed and verified against it; integer ms */
#include <stdio.h>
#include <time.h>
#include "mbedtls/x509_crt.h"

static long ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

int main(void)
{
	mbedtls_x509_crt ca, chain;
	uint32_t flags;
	long t;
	char f[64];
	int r, n = 0;

	setvbuf(stdout, 0, _IONBF, 0);
	mbedtls_x509_crt_init(&ca);
	mbedtls_x509_crt_init(&chain);
	printf("start\n");
	t = ms();
	r = mbedtls_x509_crt_parse_path(&ca, "/etc/ssl/certs/");
	for (mbedtls_x509_crt *c = &ca; c; c = c->next)
		n++;
	printf("CA directory: %ld ms (%d certificates, ret %d)\n", ms() - t, n, r);
	t = ms();
	for (int i = 1; i <= 4; i++) {
		snprintf(f, sizeof f, "/root/chain/c%d.pem", i);
		mbedtls_x509_crt_parse_file(&chain, f);
	}
	printf("chain parsed: %ld ms\n", ms() - t);
	t = ms();
	r = mbedtls_x509_crt_verify(&chain, &ca, NULL, "example.com", &flags, NULL, NULL);
	printf("chain verified: %ld ms (ret %d, flags %x)\n", ms() - t, r, flags);
	printf("done\n");
	return 0;
}
