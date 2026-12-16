/* certtime: what Dillo's first HTTPS connection costs before a byte's sent
 * -- the CA directory loaded (as Tls_load_certificates), a site's chain
 * (/root/chain/c*.pem) parsed and verified against it; integer ms */
#include <stdio.h>
#include <time.h>
#include "mbedtls/x509_crt.h"
#include <signal.h>
#include <string.h>
#include <stdlib.h>
#include <ucontext.h>
#include <sys/time.h>
#define NS 20000
static unsigned long pcs[NS];
static int npc;
static void prof(int s, siginfo_t *si, void *uc) { (void)s; (void)si; if (npc < NS) pcs[npc++] = ((ucontext_t *)uc)->uc_mcontext.gregs[16]; }
static int cmp(const void *a, const void *b) { unsigned long x = *(const unsigned long *)a, y = *(const unsigned long *)b; return x < y ? -1 : x > y; }
static void prof_on(int on)
{
	struct itimerval it;
	memset(&it, 0, sizeof it);
	if (on) it.it_interval.tv_usec = it.it_value.tv_usec = 10000;
	setitimer(ITIMER_PROF, &it, 0);
}
static void prof_dump(const char *what)
{
	qsort(pcs, npc, sizeof pcs[0], cmp);
	printf("profile %s: %d\n", what, npc);
	for (int i = 0; i < npc;) { int j = i; while (j < npc && pcs[j] == pcs[i]) j++; printf("pc %lx %d\n", pcs[i], j - i); i = j; }
	npc = 0;
}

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
	{ struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = prof; sa.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGPROF, &sa, 0); }
	prof_on(1);
	t = ms();
	r = mbedtls_x509_crt_parse_path(&ca, "/etc/ssl/certs/");
	for (mbedtls_x509_crt *c = &ca; c; c = c->next)
		n++;
	prof_on(0);
	printf("CA directory: %ld ms (%d certificates, ret %d)\n", ms() - t, n, r);
	prof_dump("ca");
	t = ms();
	for (int i = 1; i <= 4; i++) {
		snprintf(f, sizeof f, "/root/chain/c%d.pem", i);
		mbedtls_x509_crt_parse_file(&chain, f);
	}
	printf("chain parsed: %ld ms\n", ms() - t);
	prof_on(1);
	t = ms();
	r = mbedtls_x509_crt_verify(&chain, &ca, NULL, "example.com", &flags, NULL, NULL);
	prof_on(0);
	printf("chain verified: %ld ms (ret %d, flags %x)\n", ms() - t, r, flags);
	prof_dump("verify");
	printf("done\n");
	return 0;
}
