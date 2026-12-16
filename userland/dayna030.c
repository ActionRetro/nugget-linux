/*
 * dayna030: the DaynaPORT SCSI/Link (and what emulates one: the BlueSCSI's
 * network mode) as eth0 on the 68030 Macs (mac030/). The Plus has a driver
 * of its own in its kernel (arch/m68k/68000/macplus/dayna.c); here Linux's
 * own SCSI (mac_scsi) has the bus, so this speaks to the adapter through
 * SCSI generic (/dev/sg*) and gives its frames to Linux through a TAP
 * device -- the same commands as the Plus's:
 *
 *  - found by INQUIRY: vendor "Dayna", product "SCSI/Link"; its Ethernet
 *    address the first 6 of the 18 bytes of command 0x09
 *  - 0x0E enables it (CDB byte 5 bit 7)
 *  - READ(6) 08 00 00 05 F4 C0: what it has received, as [6-byte header:
 *    length (with the 4-byte CRC) and flags][frame + CRC], one or more,
 *    or a header of length 0 with nothing
 *  - WRITE(6) 0A 00 00 LL LL 80: a frame, as [4-byte header: its length]
 *    [the frame][4-byte header of length 0]
 *
 * It never interrupts: polled -- at once again while frames come, every
 * 5 ms with traffic lately, every 40 ms for 2 s after, then 4 times a
 * second; and not at all while eth0 is down (not set up yet: no address).
 * The BlueSCSI holds the system's disk too, and each poll is a command on
 * its bus -- polled all the time, everything read from the disk waited
 * behind them (the shell, the desktop: slow to start). Run at boot, in the
 * background (/etc/init.d/rcS): with no DaynaPORT on the bus, it says so
 * and goes.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <linux/if_tun.h>
#include <scsi/sg.h>

#define READ_LEN	1524		/* (as Dayna's own driver: a frame, its CRC, its header) */
#define RX_BUF		(8 * READ_LEN)	/* (more may come in one READ) */
#define FRAME_MAX	1514

static int sg = -1;

/* a 6-byte command, with data in (or out, out set) */
static int cmd(const unsigned char *cdb, unsigned char *buf, int len, int out, int *got)
{
	sg_io_hdr_t h;
	unsigned char sense[32];

	memset(&h, 0, sizeof(h));
	h.interface_id = 'S';
	h.cmd_len = 6;
	h.cmdp = (unsigned char *)cdb;
	h.dxfer_direction = !len ? SG_DXFER_NONE : out ? SG_DXFER_TO_DEV : SG_DXFER_FROM_DEV;
	h.dxferp = buf;
	h.dxfer_len = len;
	h.sbp = sense;
	h.mx_sb_len = sizeof(sense);
	h.timeout = 3000;
	if (ioctl(sg, SG_IO, &h) < 0)
		return -1;
	if (got)
		*got = len - h.resid;
	return (h.info & SG_INFO_OK_MASK) == SG_INFO_OK ? 0 : 1;
}

static int find(unsigned char mac[6])
{
	static const unsigned char inq[6] = { 0x12, 0, 0, 0, 36, 0 };
	static const unsigned char stats[6] = { 0x09, 0, 0, 0, 18, 0 };
	static const unsigned char enable[6] = { 0x0e, 0, 0, 0, 0, 0x80 };
	unsigned char b[36];
	char dev[16];
	int i, got;

	for (i = 0; i < 16; i++) {
		snprintf(dev, sizeof(dev), "/dev/sg%d", i);
		if ((sg = open(dev, O_RDWR)) < 0)
			continue;
		memset(b, 0, sizeof(b));
		if (cmd(inq, b, 36, 0, &got) == 0 && got >= 32 &&
		    !memcmp(b + 8, "Dayna", 5) && !memcmp(b + 16, "SCSI/Link", 9))
			break;
		close(sg);
		sg = -1;
	}
	if (sg < 0)
		return -1;
	memset(b, 0, sizeof(b));
	if (cmd(stats, b, 18, 0, NULL) < 0)
		return -1;
	memcpy(mac, b, 6);
	if (cmd(enable, NULL, 0, 0, NULL) != 0)
		cmd(enable, NULL, 0, 0, NULL);
	return 0;
}

/* eth0, a TAP device, with the adapter's address */
static int tap_open(const unsigned char mac[6])
{
	struct ifreq r;
	int t = open("/dev/net/tun", O_RDWR), s;

	if (t < 0)
		return -1;
	memset(&r, 0, sizeof(r));
	r.ifr_flags = IFF_TAP | IFF_NO_PI;
	strcpy(r.ifr_name, "eth0");
	if (ioctl(t, TUNSETIFF, &r) < 0) {
		close(t);
		return -1;
	}
	s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s >= 0) {
		memset(&r, 0, sizeof(r));
		strcpy(r.ifr_name, "eth0");
		r.ifr_hwaddr.sa_family = ARPHRD_ETHER;
		memcpy(r.ifr_hwaddr.sa_data, mac, 6);
		ioctl(s, SIOCSIFHWADDR, &r);
		close(s);
	}
	fcntl(t, F_SETFL, O_NONBLOCK);
	return t;
}

static void transmit(const unsigned char *f, int n)
{
	static unsigned char b[4 + FRAME_MAX + 4];
	unsigned char cdb[6] = { 0x0a, 0, 0, 0, 0, 0x80 };

	if (n > FRAME_MAX)
		return;
	memset(b, 0, sizeof(b));
	memcpy(b + 4, f, n);
	if (n < 60)
		n = 60;			/* (the shortest frame: padded) */
	b[0] = n >> 8, b[1] = n;
	cdb[3] = n >> 8, cdb[4] = n;
	cmd(cdb, b, 4 + n + 4, 1, NULL);
}

/* one READ: its frames to eth0 (how many) */
static int receive(int t)
{
	static const unsigned char cdb[6] = { 0x08, 0, 0, READ_LEN >> 8, READ_LEN & 0xff, 0xc0 };
	static unsigned char b[RX_BUF];
	int got = 0, p = 0, frames = 0;

	if (cmd(cdb, b, RX_BUF, 0, &got) < 0)
		return -1;
	while (p + 6 <= got) {
		int len = b[p] << 8 | b[p + 1];

		if (!len || len < 14 + 4 || len > FRAME_MAX + 4 || p + 6 + len > got)
			break;
		(void)!write(t, b + p + 6, len - 4);	/* (its CRC left off) */
		frames++;
		p += 6 + len;
	}
	return frames;
}

/* eth0 up (an address given: eth-up, the Network panel) */
static int is_up(void)
{
	static int s = -1;
	struct ifreq r;

	if (s < 0 && (s = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		return 1;
	memset(&r, 0, sizeof(r));
	strcpy(r.ifr_name, "eth0");
	return ioctl(s, SIOCGIFFLAGS, &r) < 0 || (r.ifr_flags & IFF_UP);
}

static long long now_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return tv.tv_sec * 1000LL + tv.tv_usec / 1000;
}

int main(int argc, char **argv)
{
	unsigned char mac[6], f[FRAME_MAX + 64];
	long long hot = 0;
	int t;

	if (find(mac) < 0) {
		fprintf(stderr, "dayna030: no DaynaPORT on the SCSI bus\n");
		return 1;
	}
	if ((t = tap_open(mac)) < 0) {
		fprintf(stderr, "dayna030: no TAP device (/dev/net/tun): %s\n", strerror(errno));
		return 1;
	}
	printf("eth0: DaynaPORT, %02x:%02x:%02x:%02x:%02x:%02x\n",
	       mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	fflush(stdout);
	if (argc < 2 || strcmp(argv[1], "-f")) {	/* (into the background) */
		if (fork() > 0)
			return 0;
		setsid();
	}
	for (;;) {
		struct pollfd p = { t, POLLIN, 0 };
		int n, sent = 0, i;
		long long now = now_ms();

		if (!is_up()) {			/* (down: the adapter left alone) */
			usleep(500000);
			while (read(t, f, sizeof(f)) > 0)
				;
			continue;
		}
		/* (a frame to send wakes it at once, whatever the wait) */
		poll(&p, 1, now < hot ? 5 : now < hot + 2000 ? 40 : 250);
		while ((n = read(t, f, sizeof(f))) > 0) {
			transmit(f, n);
			sent = 1;
		}
		n = receive(t);
		if (n > 0)
			hot = now_ms() + 1500;
		/* (just sent, nothing back: the answer's usually a ms or two
		 * behind -- asked again for some 20 ms, as the Plus's) */
		for (i = 0; sent && n == 0 && i < 8; i++) {
			usleep(2500);
			n = receive(t);
		}
		for (i = 0; n > 0 && i < 8; i++) {	/* (at once again while frames come) */
			hot = now_ms() + 1500;
			n = receive(t);
		}
	}
}
