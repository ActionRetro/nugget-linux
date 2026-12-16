/* prof: where a TLS handshake's elliptic-curve work spends its time on a
 * 68030 -- the pc sampled each 10 ms of CPU (SIGPROF), counted, printed
 * (resolved afterwards with nm on the unstripped binary) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <ucontext.h>
#include <sys/time.h>
#include <time.h>
#include "mbedtls/ecdh.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"

#define NS 20000
static unsigned long pcs[NS];
static volatile int npc;

static void prof(int sig, siginfo_t *si, void *uc)
{
	(void)sig; (void)si;
	if (npc < NS)
		pcs[npc++] = ((ucontext_t *)uc)->uc_mcontext.gregs[16];
}

static double ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int cmp(const void *a, const void *b)
{
	unsigned long x = *(const unsigned long *)a, y = *(const unsigned long *)b;
	return x < y ? -1 : x > y;
}

static mbedtls_ctr_drbg_context drbg;

int main(void)
{
	mbedtls_entropy_context e;
	mbedtls_ecdsa_context k;
	unsigned char h[32] = { 1 }, sig[200];
	size_t n;
	struct sigaction sa;
	struct itimerval it;
	double t;

	setvbuf(stdout, 0, _IONBF, 0);
	mbedtls_entropy_init(&e);
	mbedtls_ctr_drbg_init(&drbg);
	mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &e, (const unsigned char *)"p", 1);
	mbedtls_ecdsa_init(&k);
	mbedtls_ecdsa_genkey(&k, MBEDTLS_ECP_DP_SECP256R1, mbedtls_ctr_drbg_random, &drbg);
	mbedtls_ecdsa_write_signature(&k, MBEDTLS_MD_SHA256, h, 32, sig, sizeof sig, &n,
				      mbedtls_ctr_drbg_random, &drbg);
	memset(&sa, 0, sizeof sa);
	sa.sa_sigaction = prof;
	sa.sa_flags = SA_SIGINFO | SA_RESTART;
	sigaction(SIGPROF, &sa, 0);
	memset(&it, 0, sizeof it);
	it.it_interval.tv_usec = it.it_value.tv_usec = 10000;
	setitimer(ITIMER_PROF, &it, 0);
	t = ms();
	for (int i = 0; i < 2; i++)
		mbedtls_ecdsa_read_signature(&k, h, 32, sig, n);
	printf("2 P-256 verifies: %.0f ms\n", ms() - t);
	memset(&it, 0, sizeof it);
	setitimer(ITIMER_PROF, &it, 0);
	qsort(pcs, npc, sizeof pcs[0], cmp);
	printf("samples %d\n", npc);
	for (int i = 0; i < npc;) {
		int j = i;
		while (j < npc && pcs[j] == pcs[i])
			j++;
		printf("pc %lx %d\n", pcs[i], j - i);
		i = j;
	}
	printf("done\n");
	return 0;
}
