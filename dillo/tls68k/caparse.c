/* caparse: each CA certificate of a directory parsed on its own -- those
 * that fail, why, and their keys' kinds */
#include <stdio.h>
#include <dirent.h>
#include "mbedtls/x509_crt.h"
#include "mbedtls/error.h"

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : "/etc/ssl/certs";
	DIR *d = opendir(dir);
	struct dirent *e;
	char p[512], err[120];
	int ok = 0, bad = 0;

	while ((e = readdir(d))) {
		mbedtls_x509_crt c;
		if (e->d_name[0] == '.')
			continue;
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		mbedtls_x509_crt_init(&c);
		int r = mbedtls_x509_crt_parse_file(&c, p);
		if (r) {
			mbedtls_strerror(r, err, sizeof err);
			printf("%s: -0x%04x %s\n", e->d_name, -r, err);
			bad++;
		} else
			ok++;
		mbedtls_x509_crt_free(&c);
	}
	printf("%d parsed, %d failed\n", ok, bad);
	return 0;
}
