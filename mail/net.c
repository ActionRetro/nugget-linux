/*
 * net.c: NugMail's connections -- TCP, TLS by mbedTLS (implicit, or
 * STARTTLS's after), a line or so many bytes at a time. The certificate
 * checked in full (the host's name, the chain to a trusted CA); the CAs
 * from /etc/ssl/nugget-ca.bin as they're needed (each with its subject:
 * build-dillo.sh's), as Dillo does.
 *
 * On a 16 MHz 68030 a handshake's public key arithmetic is the most of it
 * (mbedTLS patched: dillo/tls68k), so, as Dillo's:
 *  - tiers: RSA key exchange offered alone first (the 68030's part one RSA
 *    operation, ms), then ECDHE with an RSA certificate, then anything --
 *    each only if the server refused the one before; remembered per host
 *  - (RSA key exchange's certificates saying "digital signature" only, most
 *    now, fine: the TLS layer's keyUsage check is the handshake's, not done)
 *  - each host's last session resumed (no public key arithmetic at all)
 *  - the certificate checked after the handshake, not during it: its chain's
 *    signatures (an RSA-4096 among them, seconds here) the server waited
 *    out mid-handshake, and some don't (Gmail's SMTP reset the connection);
 *    nothing's sent before it's checked. One checked before for the host
 *    (a resumed session's) not checked again.
 *  - each host's tier, last session and certificate found good kept on the
 *    disk too (/var/cache/nugtls, root's alone), for the next program: a
 *    session resumed, a certificate not checked again (if it's not run out)
 *    -- nugpkg's each run, NugMail started again, a VisualLua program's,
 *    seconds saved each time.
 */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/error.h"
#include "net.h"

#define CA_BUNDLE "/etc/ssl/nugget-ca.bin"
#define TLS_CACHE "/var/cache/nugtls"	/* (a file a host: its tier, session, certificate) */
#define TIMEOUT_S 90		/* (a read: a slow handshake's counted too) */

struct net {
	int fd;
	int tls, verify;
	mbedtls_ssl_context ssl;
	char host[128];
	unsigned char buf[4096];
	int bp, bn;		/* (read ahead: buf[bp .. bn)) */
	int eof;		/* (the other end closed: fill's 0) */
	int sock_err;		/* (the socket's errno when a send or receive failed) */
};

static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context drbg;
static mbedtls_ssl_config conf[3];	/* (tier 0 RSA key exchange, 1 ECDHE-RSA, 2 any) */
static int inited;

static struct hostmem {
	char host[128];
	int tier;
	mbedtls_ssl_session *session;
	unsigned char *ok_der;	/* (the certificate last found good for it) */
	size_t ok_len;
} hosts[8];

static void cache_load(struct hostmem *hm);

static struct hostmem *host_mem(const char *host)
{
	int i, free_i = -1;

	for (i = 0; i < 8; i++) {
		if (!strcmp(hosts[i].host, host))
			return &hosts[i];
		if (!hosts[i].host[0] && free_i < 0)
			free_i = i;
	}
	if (free_i < 0)
		free_i = 0;
	free(hosts[free_i].ok_der);
	if (hosts[free_i].session) {
		mbedtls_ssl_session_free(hosts[free_i].session);
		free(hosts[free_i].session);
	}
	memset(&hosts[free_i], 0, sizeof hosts[free_i]);
	snprintf(hosts[free_i].host, sizeof hosts[free_i].host, "%s", host);
	cache_load(&hosts[free_i]);	/* (what an earlier program learned of it) */
	return &hosts[free_i];
}

/* ---- what's known of a host, kept for the next program ---- */

/* its file's name: the host's, if it's a name (letters, digits, - and .) */
static int cache_path(const struct hostmem *hm, char *out, int n)
{
	const char *p;

	for (p = hm->host; *p; p++)
		if (!(*p >= 'a' && *p <= 'z') && !(*p >= 'A' && *p <= 'Z') && !(*p >= '0' && *p <= '9') &&
		    *p != '-' && *p != '.')
			return -1;
	if (!hm->host[0] || hm->host[0] == '.')
		return -1;
	snprintf(out, n, "%s/%s", TLS_CACHE, hm->host);
	return 0;
}

/* "NTC1", its tier; the session's length and bytes; the certificate's */
static void cache_load(struct hostmem *hm)
{
	char path[200];
	unsigned char *b = NULL;
	long len;
	FILE *f;
	size_t sl, cl;

	if (cache_path(hm, path, sizeof path) || !(f = fopen(path, "rb")))
		return;
	if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 12 && len < 65536 && fseek(f, 0, SEEK_SET) == 0 &&
	    (b = malloc(len)) && fread(b, 1, len, f) == (size_t)len && !memcmp(b, "NTC1", 4)) {
		sl = (size_t)b[8] << 24 | b[9] << 16 | b[10] << 8 | b[11];
		if (b[4] <= 2 && 12 + sl + 4 <= (size_t)len) {
			const unsigned char *c = b + 12 + sl;

			cl = (size_t)c[0] << 24 | c[1] << 16 | c[2] << 8 | c[3];
			if (16 + sl + cl == (size_t)len) {
				hm->tier = b[4];
				if (sl && (hm->session = calloc(1, sizeof *hm->session))) {
					mbedtls_ssl_session_init(hm->session);
					if (mbedtls_ssl_session_load(hm->session, b + 12, sl)) {
						mbedtls_ssl_session_free(hm->session);
						free(hm->session);
						hm->session = NULL;
					}
				}
				if (cl && (hm->ok_der = malloc(cl))) {
					memcpy(hm->ok_der, c + 4, cl);
					hm->ok_len = cl;
				}
			}
		}
	}
	free(b);
	fclose(f);
}

static void put32(FILE *f, size_t v)
{
	fputc(v >> 24, f);
	fputc(v >> 16 & 255, f);
	fputc(v >> 8 & 255, f);
	fputc(v & 255, f);
}

static void cache_save(const struct hostmem *hm)
{
	char path[200], tmp[210];
	unsigned char *sb = NULL;
	size_t sl = 0;
	FILE *f;

	if (cache_path(hm, path, sizeof path))
		return;
	if (hm->session) {
		mbedtls_ssl_session_save(hm->session, NULL, 0, &sl);	/* (its size) */
		if (sl && (!(sb = malloc(sl)) || mbedtls_ssl_session_save(hm->session, sb, sl, &sl)))
			sl = 0;
	}
	mkdir(TLS_CACHE, 0700);
	snprintf(tmp, sizeof tmp, "%s.%d", path, (int)getpid());
	if ((f = fopen(tmp, "wb"))) {
		int ok;

		fwrite("NTC1", 1, 4, f);
		put32(f, (size_t)hm->tier << 24);	/* (the tier in its first byte) */
		put32(f, sl);
		if (sl)
			fwrite(sb, 1, sl, f);
		put32(f, hm->ok_der ? hm->ok_len : 0);
		if (hm->ok_der)
			fwrite(hm->ok_der, 1, hm->ok_len, f);
		ok = fclose(f) == 0;
		if (!ok || rename(tmp, path))
			unlink(tmp);
	}
	free(sb);
}

/* ---- the trusted CAs, as they're needed ---- */

static unsigned char *ca;
static size_t ca_len;

static void ca_load(void)
{
	FILE *f;
	long n;

	if (ca || !(f = fopen(CA_BUNDLE, "rb")))
		return;
	if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 &&
	    (ca = malloc(n)) && fread(ca, 1, n, f) == (size_t)n)
		ca_len = n;
	else {
		free(ca);
		ca = NULL;
	}
	fclose(f);
}

static int ca_cb(void *ctx, mbedtls_x509_crt const *child, mbedtls_x509_crt **cand)
{
	mbedtls_x509_crt *list = NULL;
	size_t p = 0;

	(void)ctx;
	ca_load();
	while (ca && p + 6 <= ca_len) {
		size_t sl = ca[p] << 8 | ca[p + 1], cl;

		if (p + 6 + sl > ca_len)
			break;
		cl = (size_t)ca[p + 2 + sl] << 24 | ca[p + 3 + sl] << 16 | ca[p + 4 + sl] << 8 |
		     ca[p + 5 + sl];
		if (p + 6 + sl + cl > ca_len)
			break;
		if (sl == child->issuer_raw.len && !memcmp(ca + p + 2, child->issuer_raw.p, sl)) {
			if (!list) {
				if (!(list = calloc(1, sizeof *list)))
					return -1;
				mbedtls_x509_crt_init(list);
			}
			mbedtls_x509_crt_parse_der(list, ca + p + 6 + sl, cl);
		}
		p += 6 + sl + cl;
	}
	*cand = list;
	return 0;
}

static int tls_init(void)
{
	static const uint16_t rsa_sigs[] = {
		MBEDTLS_TLS1_3_SIG_RSA_PSS_RSAE_SHA256, MBEDTLS_TLS1_3_SIG_RSA_PKCS1_SHA256,
		MBEDTLS_TLS1_3_SIG_RSA_PSS_RSAE_SHA384, MBEDTLS_TLS1_3_SIG_RSA_PKCS1_SHA384,
		MBEDTLS_TLS1_3_SIG_RSA_PSS_RSAE_SHA512, MBEDTLS_TLS1_3_SIG_RSA_PKCS1_SHA512,
		MBEDTLS_TLS1_3_SIG_NONE
	};
	static const uint16_t groups[] = {
		MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1, MBEDTLS_SSL_IANA_TLS_GROUP_X25519,
		MBEDTLS_SSL_IANA_TLS_GROUP_SECP384R1, MBEDTLS_SSL_IANA_TLS_GROUP_NONE
	};
	static int *kx, *rsa;
	const int *all = mbedtls_ssl_list_ciphersuites();
	int n = 0, i, k = 0, r = 0;

	if (inited)
		return 0;
	mbedtls_entropy_init(&entropy);
	mbedtls_ctr_drbg_init(&drbg);
	if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
				  (const unsigned char *)"nugmail", 7))
		return -1;
	while (all[n])
		n++;
	kx = calloc(n + 1, sizeof *kx);
	rsa = calloc(n + 1, sizeof *rsa);
	for (i = 0; i < n; i++) {
		const mbedtls_ssl_ciphersuite_t *cs = mbedtls_ssl_ciphersuite_from_id(all[i]);
		const char *name = cs ? mbedtls_ssl_ciphersuite_get_name(cs) : "";

		if (!cs || strstr(name, "PSK"))
			continue;
		if (!strncmp(name, "TLS-RSA-WITH-", 13))
			kx[k++] = all[i];
		else if (strstr(name, "-RSA-"))
			rsa[r++] = all[i];
	}
	for (i = 0; i < 3; i++) {
		mbedtls_ssl_config *c = &conf[i];

		mbedtls_ssl_config_init(c);
		mbedtls_ssl_config_defaults(c, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
					    MBEDTLS_SSL_PRESET_DEFAULT);
#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
		mbedtls_ssl_conf_max_tls_version(c, MBEDTLS_SSL_VERSION_TLS1_2);
#endif
		/* (checked after the handshake: cert_check) */
		mbedtls_ssl_conf_authmode(c, MBEDTLS_SSL_VERIFY_NONE);
		mbedtls_ssl_conf_ca_cb(c, ca_cb, NULL);
		mbedtls_ssl_conf_rng(c, mbedtls_ctr_drbg_random, &drbg);
		mbedtls_ssl_conf_session_tickets(c, MBEDTLS_SSL_SESSION_TICKETS_ENABLED);
		mbedtls_ssl_conf_groups(c, groups);
		if (i < 2)
			mbedtls_ssl_conf_sig_algs(c, rsa_sigs);
	}
	mbedtls_ssl_conf_ciphersuites(&conf[0], kx);
	mbedtls_ssl_conf_ciphersuites(&conf[1], rsa);
	inited = 1;
	return 0;
}

/* ---- the socket's own reads and writes (for mbedTLS too) ---- */

static int sock_send(void *ctx, const unsigned char *b, size_t n)
{
	int r;

	do
		r = send(((struct net *)ctx)->fd, b, n, MSG_NOSIGNAL);
	while (r < 0 && errno == EINTR);
	if (r < 0)
		((struct net *)ctx)->sock_err = errno;
	return r < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : r;
}

static int sock_recv(void *ctx, unsigned char *b, size_t n)
{
	int r;

	do
		r = recv(((struct net *)ctx)->fd, b, n, 0);
	while (r < 0 && errno == EINTR);
	if (r == 0)
		return MBEDTLS_ERR_SSL_CONN_EOF;
	if (r < 0)
		((struct net *)ctx)->sock_err = errno;
	return r < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : r;
}

static int tcp_connect(const char *host, int port, char *err, int errn)
{
	struct addrinfo hints, *res, *a;
	char ps[8];
	int fd = -1, r;
	struct timeval tv = { TIMEOUT_S, 0 };

	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	snprintf(ps, sizeof ps, "%d", port);
	if ((r = getaddrinfo(host, ps, &hints, &res))) {
		snprintf(err, errn, "Can't find %s (%s).", host, gai_strerror(r));
		return -1;
	}
	for (a = res; a; a = a->ai_next) {
		fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
		if (fd < 0)
			continue;
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
		setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
		if (connect(fd, a->ai_addr, a->ai_addrlen) == 0)
			break;
		close(fd);
		fd = -1;
	}
	freeaddrinfo(res);
	if (fd < 0)
		snprintf(err, errn, "Can't connect to %s:%d (%s).", host, port, strerror(errno));
	return fd;
}

/* the handshake on n's socket: 0, or -1 (err says why), or 1 refused (the next tier) */
static int verify_peer(struct net *n, struct hostmem *hm, char *err, int errn);

static int handshake(struct net *n, struct hostmem *hm, char *err, int errn)
{
	int r;

	mbedtls_ssl_init(&n->ssl);
	if ((r = mbedtls_ssl_setup(&n->ssl, &conf[hm->tier])) ||
	    (r = mbedtls_ssl_set_hostname(&n->ssl, n->host))) {
		snprintf(err, errn, "TLS setup failed (-0x%04x).", -r);
		return -1;
	}
	mbedtls_ssl_set_bio(&n->ssl, n, sock_send, sock_recv, NULL);
	if (hm->session)
		mbedtls_ssl_set_session(&n->ssl, hm->session);
	while ((r = mbedtls_ssl_handshake(&n->ssl)))
		if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE)
			break;
	if (r) {
		char m[100];

		if ((r == MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE || r == MBEDTLS_ERR_SSL_CONN_EOF ||
		     r == MBEDTLS_ERR_SSL_HANDSHAKE_FAILURE) && hm->tier < 2) {
			hm->tier++;
			mbedtls_ssl_free(&n->ssl);
			return 1;
		}
		if (n->sock_err == ECONNRESET || n->sock_err == EPIPE)
			snprintf(err, errn, "TLS with %s failed: the server closed the connection.", n->host);
		else if (n->sock_err == EAGAIN || n->sock_err == EWOULDBLOCK)
			snprintf(err, errn, "TLS with %s failed: the server stopped answering.", n->host);
		else {
			mbedtls_strerror(r, m, sizeof m);
			snprintf(err, errn, "TLS with %s failed: %s.", n->host, m);
		}
		mbedtls_ssl_free(&n->ssl);
		return -1;
	}
	if (n->verify == 1 && verify_peer(n, hm, err, errn)) {
		mbedtls_ssl_free(&n->ssl);
		return -1;
	}
	if (!hm->session) {
		hm->session = calloc(1, sizeof *hm->session);
		if (hm->session)
			mbedtls_ssl_session_init(hm->session);
	} else {
		mbedtls_ssl_session_free(hm->session);
		mbedtls_ssl_session_init(hm->session);
	}
	if (hm->session)
		mbedtls_ssl_get_session(&n->ssl, hm->session);
	n->tls = 1;
	if (n->verify != 2)		/* (checked, or not to be: kept for the next program) */
		cache_save(hm);
	return 0;
}

/* the certificate: its chain to a trusted CA, the host's name (the same one
 * as last time for the host: as it was) -- 0, or -1 and err says why */
static int verify_peer(struct net *n, struct hostmem *hm, char *err, int errn)
{
	uint32_t flags = 0;

	{
		const mbedtls_x509_crt *peer = mbedtls_ssl_get_peer_cert(&n->ssl);

		if (!peer)
			flags = MBEDTLS_X509_BADCERT_MISSING;
		else if (!(hm->ok_der && hm->ok_len == peer->raw.len &&
			   !memcmp(hm->ok_der, peer->raw.p, peer->raw.len) &&
			   !mbedtls_x509_time_is_past(&peer->valid_to))) {	/* (not run out since) */
			if (mbedtls_x509_crt_verify_with_ca_cb((mbedtls_x509_crt *)peer, ca_cb, NULL,
							       &mbedtls_x509_crt_profile_default,
							       n->host, &flags, NULL, NULL) && !flags)
				flags = MBEDTLS_X509_BADCERT_NOT_TRUSTED;
			if (!flags && (hm->ok_der = realloc(hm->ok_der, peer->raw.len))) {
				memcpy(hm->ok_der, peer->raw.p, peer->raw.len);
				hm->ok_len = peer->raw.len;
			}
		}
	}
	if (flags) {
		char m[100];

		mbedtls_x509_crt_verify_info(m, sizeof m, "", flags);
		m[strcspn(m, "\n")] = 0;
		snprintf(err, errn, "%s's certificate: %s.", n->host, m);
		return -1;
	}
	return 0;
}

/* (verify 2's: the certificate checked now, after the request's sent --
 * checking it takes seconds at 16 MHz, and a server waiting for a request
 * meanwhile (GitHub's) gave up on the connection; nothing's read from it
 * till it's checked) */
int net_verify(struct net *n, char *err, int errn)
{
	if (!n->tls || n->verify != 2)
		return 0;
	struct hostmem *hm = host_mem(n->host);

	if (verify_peer(n, hm, err, errn))
		return -1;
	n->verify = 1;
	cache_save(hm);			/* (checked now: kept for the next program) */
	return 0;
}

static struct net *net_connect(const char *host, int port, int tls, int verify, char *err, int errn)
{
	struct net *n;
	struct hostmem *hm;

	if (tls && tls_init()) {
		snprintf(err, errn, "TLS couldn't start.");
		return NULL;
	}
	hm = host_mem(host);
	for (;;) {
		int fd = tcp_connect(host, port, err, errn), r;

		if (fd < 0)
			return NULL;
		n = calloc(1, sizeof *n);
		n->fd = fd;
		n->verify = verify;
		snprintf(n->host, sizeof n->host, "%s", host);
		if (!tls)
			return n;
		r = handshake(n, hm, err, errn);
		if (r == 0)
			return n;
		close(fd);
		free(n);
		if (r < 0)
			return NULL;
		/* (1: refused -- the next tier, at once) */
	}
}

struct net *net_open(const char *host, int port, int tls, int verify, char *err, int errn)
{
	return net_connect(host, port, tls, verify, err, errn);
}

int net_starttls(struct net *n, char *err, int errn, int verify)
{
	struct hostmem *hm;
	int r;

	if (tls_init()) {
		snprintf(err, errn, "TLS couldn't start.");
		return -1;
	}
	hm = host_mem(n->host);
	n->verify = verify;
	r = handshake(n, hm, err, errn);
	if (r == 1)	/* (1: refused -- the next tier's for a new connection) */
		snprintf(err, errn, "%s refused the TLS offered.", n->host);
	return r;
}

void net_close(struct net *n)
{
	if (!n)
		return;
	if (n->tls) {
		mbedtls_ssl_close_notify(&n->ssl);
		mbedtls_ssl_free(&n->ssl);
	}
	close(n->fd);
	free(n);
}

int net_write(struct net *n, const void *p, int len)
{
	const unsigned char *b = p;
	int done = 0, r;

	while (done < len) {
		if (n->tls) {
			r = mbedtls_ssl_write(&n->ssl, b + done, len - done);
			if (r == MBEDTLS_ERR_SSL_WANT_WRITE || r == MBEDTLS_ERR_SSL_WANT_READ)
				continue;
		} else
			r = sock_send(n, b + done, len - done);
		if (r <= 0)
			return -1;
		done += r;
	}
	return 0;
}

int net_printf(struct net *n, const char *fmt, ...)
{
	char b[2048];
	va_list ap;
	int len;

	va_start(ap, fmt);
	len = vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	if (len < 0 || len >= (int)sizeof b)
		return -1;
	return net_write(n, b, len);
}

static int fill(struct net *n)
{
	int r;

	n->bp = 0;
	for (;;) {
		if (n->tls) {
			r = mbedtls_ssl_read(&n->ssl, n->buf, sizeof n->buf);
			if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
				continue;
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
			if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
				continue;
#endif
			if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
				r = 0;
		} else
			r = sock_recv(n, n->buf, sizeof n->buf);
		break;
	}
	n->bn = r > 0 ? r : 0;
	n->eof = r == 0 || r == MBEDTLS_ERR_SSL_CONN_EOF;	/* (closed, or TLS's close_notify) */
	return r > 0 ? r : -1;
}

int net_getline(struct net *n, char *line, int max)
{
	int k = 0;

	for (;;) {
		if (n->bp >= n->bn && fill(n) < 0)
			{
				if (!k)
					return -1;
				line[k] = 0;
				return k;
			}
		while (n->bp < n->bn) {
			char c = n->buf[n->bp++];

			if (c == '\n') {
				if (k && line[k - 1] == '\r')
					k--;
				line[k] = 0;
				return k;
			}
			if (k < max - 1)
				line[k++] = c;
		}
	}
}

int net_read_some(struct net *n, void *p, int len)
{
	int m;

	if (n->bp >= n->bn && fill(n) < 0)
		return n->eof ? 0 : -1;
	m = n->bn - n->bp;
	if (m > len)
		m = len;
	memcpy(p, n->buf + n->bp, m);
	n->bp += m;
	return m;
}

int net_read(struct net *n, void *p, int len)
{
	unsigned char *b = p;
	int done = 0;

	while (done < len) {
		int m;

		if (n->bp >= n->bn && fill(n) < 0)
			return -1;
		m = n->bn - n->bp;
		if (m > len - done)
			m = len - done;
		memcpy(b + done, n->buf + n->bp, m);
		n->bp += m;
		done += m;
	}
	return 0;
}
