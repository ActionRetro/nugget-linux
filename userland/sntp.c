/*
 * sntp: the time from a time server (SNTP, RFC 4330), for the desktop's
 * Settings ("Set the clock from the Internet").
 *
 *   sntp [SERVER...]     (else pool.ntp.org, then time.google.com)
 *
 * Prints the seconds since 1970, UTC, and exits 0; exits 1 if no server
 * answered. It doesn't set the clock: the desktop does, in local time (the
 * Plus's clock chip keeps local time, as Mac OS's does), from its time
 * zone. Each server is asked up to twice, 3 seconds each.
 *
 * No stdio (as fetch.c): the number written by hand, the program small.
 */
#include <string.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>

#define NTP_1970	2208988800UL	/* 1900 to 1970, in seconds */

static int ask(const char *host, unsigned long *secs)
{
	struct hostent *h = gethostbyname(host);
	struct sockaddr_in a;
	unsigned char p[48];
	int s, i, n;

	if (!h || h->h_addrtype != AF_INET)
		return 0;
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(123);
	memcpy(&a.sin_addr, h->h_addr_list[0], 4);
	s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0)
		return 0;
	for (i = 0; i < 2; i++) {
		struct timeval tv = { 3, 0 };
		fd_set rd;

		memset(p, 0, sizeof(p));
		p[0] = 0x23;		/* (no leap warning, version 4, a client) */
		if (sendto(s, p, sizeof(p), 0, (struct sockaddr *)&a, sizeof(a)) != sizeof(p))
			break;
		FD_ZERO(&rd);
		FD_SET(s, &rd);
		if (select(s + 1, &rd, NULL, NULL, &tv) <= 0)
			continue;
		n = recv(s, p, sizeof(p), 0);
		/* (a server's answer, mode 4, with a time: its transmit time,
		 * rounded to the second) */
		if (n >= 48 && (p[0] & 7) == 4 && p[1] != 0) {
			unsigned long t = (unsigned long)p[40] << 24 | p[41] << 16 | p[42] << 8 | p[43];

			close(s);
			*secs = t - NTP_1970 + (p[44] >= 0x80);
			return t != 0;
		}
	}
	close(s);
	return 0;
}

int main(int argc, char **argv)
{
	static const char *const dflt[] = { "pool.ntp.org", "time.google.com" };
	unsigned long t;
	char b[16], *q = b + sizeof(b);
	int i, n = argc > 1 ? argc - 1 : 2;

	for (i = 0; i < n; i++)
		if (ask(argc > 1 ? argv[i + 1] : dflt[i], &t)) {
			*--q = '\n';
			do
				*--q = '0' + t % 10;
			while (t /= 10);
			return write(1, q, b + sizeof(b) - q) < 0;
		}
	return 1;
}
