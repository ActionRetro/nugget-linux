/* cbtest: a chain (/root/chain or argv[1]/c*.pem) verified as Dillo does it
 * -- the trusted CAs from nugget-ca.bin through the callback -- the flags */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "mbedtls/x509_crt.h"
#include "mbedtls/platform.h"

static unsigned char *bundle;
static size_t blen;

static int ca_cb(void *ctx, mbedtls_x509_crt const *child, mbedtls_x509_crt **cand)
{
	mbedtls_x509_crt *list = NULL;
	size_t p = 0;

	(void)ctx;
	while (p + 6 <= blen) {
		size_t sl = bundle[p] << 8 | bundle[p + 1], cl;
		cl = (size_t)bundle[p + 2 + sl] << 24 | bundle[p + 3 + sl] << 16 | bundle[p + 4 + sl] << 8 | bundle[p + 5 + sl];
		if (sl == child->issuer_raw.len && !memcmp(bundle + p + 2, child->issuer_raw.p, sl)) {
			if (!list) { list = mbedtls_calloc(1, sizeof(*list)); mbedtls_x509_crt_init(list); }
			int r = mbedtls_x509_crt_parse_der(list, bundle + p + 6 + sl, cl);
			printf("  callback: a CA for it (parse %d)\n", r);
		}
		p += 6 + sl + cl;
	}
	*cand = list;
	return 0;
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : "/root/chain";
	char f[256], info[512];
	mbedtls_x509_crt chain;
	uint32_t flags;
	FILE *fp = fopen(argc > 2 ? argv[2] : "/etc/ssl/nugget-ca.bin", "rb");

	fseek(fp, 0, SEEK_END); blen = ftell(fp); fseek(fp, 0, SEEK_SET);
	bundle = malloc(blen); fread(bundle, 1, blen, fp); fclose(fp);
	mbedtls_x509_crt_init(&chain);
	for (int i = 1; i <= 4; i++) {
		snprintf(f, sizeof f, "%s/c%d.pem", dir, i);
		mbedtls_x509_crt_parse_file(&chain, f);
	}
	int r = mbedtls_x509_crt_verify_with_ca_cb(&chain, ca_cb, NULL, &mbedtls_x509_crt_profile_default, "example.com", &flags, NULL, NULL);
	mbedtls_x509_crt_verify_info(info, sizeof info, "  ", flags);
	printf("verify %d flags %x\n%s", r, flags, info);
	return 0;
}
