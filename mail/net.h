/* net.h: NugMail's connections (net.c): TCP, TLS (implicit or STARTTLS) */
#ifndef NUGMAIL_NET_H
#define NUGMAIL_NET_H

#ifdef __cplusplus
extern "C" {
#endif

struct net;

/* a connection to host:port, TLS at once if tls; NULL and err said if not */
/* verify 0: the certificate not checked (a server's own, self-signed); 2:
 * checked later, by net_verify, after a request's been sent (a server that
 * won't wait while it's checked: GitHub's) -- nothing read before that */
struct net *net_open(const char *host, int port, int tls, int verify, char *err, int errn);
int net_verify(struct net *n, char *err, int errn);	/* 0, or -1 and err why */
/* (after STARTTLS's OK) 0; -1; 1 refused: connect again (the next tier then) */
int net_starttls(struct net *n, char *err, int errn, int verify);
void net_close(struct net *n);
int net_write(struct net *n, const void *p, int len);	/* 0, or -1 */
int net_printf(struct net *n, const char *fmt, ...);
int net_getline(struct net *n, char *line, int max);	/* its length (CRLF off), or -1 */
int net_read(struct net *n, void *p, int len);		/* exactly len: 0, or -1 */
int net_read_some(struct net *n, void *p, int len);	/* what's come, up to len: 0 the end, -1 */

#ifdef __cplusplus
}
#endif
#endif
