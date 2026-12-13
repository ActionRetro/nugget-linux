/*
 * modem: the WiFi modem on a serial port (nugapp/nugmodem.c), from the
 * shell.
 *
 *   modem [-d DEV] [-s BAUD] at CMD       a command ("modem at I"): what
 *                                         it says, and OK or ERROR
 *   modem [-d DEV] [-s BAUD] [-i] get URL an http:// page to stdout (-i:
 *                                         with its headers)
 *   modem [-d DEV] [-s BAUD] speed N      the modem's speed to N (from
 *                                         BAUD), saved (AT$SB=N, AT&W)
 *
 * DEV /dev/ttyS0 and BAUD 9600, or $MODEM and $MODEM_BAUD. (The modem
 * starts at 300: `modem -s 300 speed 9600` once.)
 */
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include "nugapp/nugmodem.h"

static void out(int fd, const char *s)
{
	write(fd, s, strlen(s));
}

static int fail(const char *a, const char *b)
{
	out(2, "modem: ");
	out(2, a);
	out(2, b);
	out(2, "\n");
	return 1;
}

static const char *dev = "/dev/ttyS0";
static int baud = 9600;

static int open_it(void)
{
	if (nug_modem_open(dev, baud) < 0) {
		fail("no modem answering on ", dev);
		return -1;
	}
	return 0;
}

static int at(const char *cmd)
{
	char reply[1024];
	int r;

	if (open_it() < 0)
		return 1;
	if (!strncmp(cmd, "AT", 2) || !strncmp(cmd, "at", 2))
		cmd += 2;
	r = nug_modem_cmd(cmd, reply, sizeof(reply), 10000);
	out(1, reply);
	out(1, r == 0 ? "OK\n" : r == -1 ? "ERROR\n" : "(no answer)\n");
	nug_modem_close();
	return r != 0;
}

static int speed(const char *n)
{
	char c[16] = "$SB=";
	int r;

	if (open_it() < 0)
		return 1;
	strncat(c, n, 8);
	nug_modem_cmd(c, NULL, 0, 3000);	/* (it changes in 5 s) */
	nug_modem_close();
	sleep(6);
	baud = atoi(n);
	if (open_it() < 0)
		return 1;
	r = nug_modem_cmd("&W", NULL, 0, 3000);
	nug_modem_close();
	out(1, r == 0 ? "saved\n" : "not saved\n");
	return r != 0;
}

static int get(const char *url, int headers)
{
	char host[128], req[512], buf[1024];
	const char *p, *path;
	int port = 80, n, k, hdr = !headers, nl = 0, i;

	if (strncmp(url, "http://", 7))
		return fail("only http:// addresses: ", url);
	p = url + 7;
	for (k = 0; *p && *p != '/' && *p != ':' && k < (int)sizeof(host) - 1; p++)
		host[k++] = *p;
	host[k] = 0;
	if (*p == ':')
		port = strtol(p + 1, (char **)&p, 10);
	path = *p ? p : "/";
	if (open_it() < 0)
		return 1;
	if (nug_modem_dial(host, port, 30000) < 0) {
		nug_modem_close();
		return fail("no connection to ", host);
	}
	req[0] = 0;
	strcat(req, "GET ");
	strncat(req, path, 300);
	strcat(req, " HTTP/1.0\r\nHost: ");
	strcat(req, host);
	strcat(req, "\r\nUser-Agent: Nugget-Linux-modem\r\nConnection: close\r\n\r\n");
	write(nug_modem_fd(), req, strlen(req));
	while ((n = nug_modem_read(buf, sizeof(buf), 30000)) > 0) {
		i = 0;
		while (hdr && i < n) {		/* the headers: up to a blank line */
			char c = buf[i++];

			if (c == '\n') {
				if (nl) {
					hdr = 0;
					break;
				}
				nl = 1;
			} else if (c != '\r')
				nl = 0;
		}
		if (!hdr && i < n)
			write(1, buf + i, n - i);
	}
	if (n == -4)
		fail("timed out: ", url);
	nug_modem_close();
	return n < 0;
}

int main(int argc, char **argv)
{
	int i = 1, headers = 0;
	char *e;

	if ((e = getenv("MODEM")))
		dev = e;
	if ((e = getenv("MODEM_BAUD")))
		baud = atoi(e);
	for (; i < argc && argv[i][0] == '-'; i++) {
		if (!strcmp(argv[i], "-d") && i + 1 < argc)
			dev = argv[++i];
		else if (!strcmp(argv[i], "-s") && i + 1 < argc)
			baud = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-i"))
			headers = 1;
		else
			break;
	}
	if (i + 1 < argc && !strcmp(argv[i], "at"))
		return at(argv[i + 1]);
	if (i + 1 < argc && !strcmp(argv[i], "get"))
		return get(argv[i + 1], headers);
	if (i + 1 < argc && !strcmp(argv[i], "speed"))
		return speed(argv[i + 1]);
	out(2, "usage: modem [-d DEV] [-s BAUD] at CMD | [-i] get URL | speed N\n");
	return 2;
}
