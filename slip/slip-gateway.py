#!/usr/bin/env python3
"""SLIP <-> TUN gateway for the Mac Plus.

Carries IP packets between a SLIP link and a Linux TUN interface; the host
(or container) then routes and NATs them like any other interface.

  slip-gateway.py --tun slmac --listen 5555           # MAME bitbanger socket
  slip-gateway.py --tun slmac --serial /dev/ttyUSB0 --baud 19200

The TUN interface must already exist and be configured (see entrypoint.sh).
"""
import argparse
import fcntl
import os
import select
import socket
import struct
import sys
import termios
import tty

END, ESC, ESC_END, ESC_ESC = 0xC0, 0xDB, 0xDC, 0xDD
TUNSETIFF = 0x400454CA
IFF_TUN, IFF_NO_PI = 0x0001, 0x1000


def open_tun(name):
    fd = os.open('/dev/net/tun', os.O_RDWR)
    fcntl.ioctl(fd, TUNSETIFF, struct.pack('16sH', name.encode(), IFF_TUN | IFF_NO_PI))
    return fd


def csum(data):
    if len(data) % 2:
        data += b'\0'
    total = sum(struct.unpack('!%dH' % (len(data) // 2), data))
    while total >> 16:
        total = (total & 0xffff) + (total >> 16)
    return ~total & 0xffff


def fix_l4_checksum(pkt):
    """Recompute the TCP/UDP checksum of an IPv4 packet.

    Packets forwarded from a checksum-offloading NIC (Docker's, for one)
    reach the TUN device with the checksum not filled in, and the Mac drops
    them. Cheaper here than on a 68000 anyway.
    """
    ihl = (pkt[0] & 0x0f) * 4
    proto = pkt[9]
    if proto not in (6, 17) or len(pkt) < ihl + 8 or struct.unpack('!H', pkt[6:8])[0] & 0x1fff:
        return pkt                       # not TCP/UDP, or a later fragment
    seg = bytearray(pkt[ihl:struct.unpack('!H', pkt[2:4])[0]])
    off = 16 if proto == 6 else 6
    if len(seg) < off + 2:
        return pkt
    if proto == 17 and seg[6:8] == b'\0\0':
        return pkt                       # UDP without checksum
    seg[off:off + 2] = b'\0\0'
    pseudo = pkt[12:20] + struct.pack('!BBH', 0, proto, len(seg))
    c = csum(pseudo + bytes(seg))
    if proto == 17 and c == 0:
        c = 0xffff
    seg[off:off + 2] = struct.pack('!H', c)
    return pkt[:ihl] + bytes(seg) + pkt[ihl + len(seg):]


def slip_encode(pkt):
    out = bytearray([END])
    for b in pkt:
        if b == END:
            out += bytes([ESC, ESC_END])
        elif b == ESC:
            out += bytes([ESC, ESC_ESC])
        else:
            out.append(b)
    out.append(END)
    return bytes(out)


class SlipDecoder:
    def __init__(self):
        self.buf = bytearray()
        self.esc = False

    def feed(self, data):
        pkts = []
        for b in data:
            if self.esc:
                self.buf.append(END if b == ESC_END else ESC if b == ESC_ESC else b)
                self.esc = False
            elif b == ESC:
                self.esc = True
            elif b == END:
                if self.buf:
                    pkts.append(bytes(self.buf))
                self.buf = bytearray()
            else:
                self.buf.append(b)
        return pkts


def open_serial(path, baud):
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)
    attrs = termios.tcgetattr(fd)
    speed = getattr(termios, 'B%d' % baud)
    attrs[4] = attrs[5] = speed
    attrs[2] &= ~termios.CRTSCTS
    attrs[2] |= termios.CLOCAL | termios.CREAD
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def log(msg):
    print('[slip-gateway] ' + msg, flush=True)


def run(link_read, link_write, link_fd, tun):
    dec = SlipDecoder()
    rx = tx = 0
    while True:
        r, _, _ = select.select([link_fd, tun], [], [])
        if link_fd in r:
            data = link_read()
            if not data:
                log('link closed (%d packets in, %d out)' % (rx, tx))
                return
            for pkt in dec.feed(data):
                if len(pkt) >= 20 and pkt[0] >> 4 == 4:
                    os.write(tun, pkt)
                    rx += 1
                    if rx <= 3:
                        log('first packets from the Mac: %d bytes' % len(pkt))
        if tun in r:
            pkt = os.read(tun, 2048)
            if pkt and pkt[0] >> 4 == 4:      # IPv4 only
                frame = slip_encode(fix_l4_checksum(pkt))
                link_write(frame)
                tx += 1
                if tx <= 2 and os.environ.get('SLIP_DEBUG'):
                    log('to the Mac: ' + frame.hex())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tun', default='slmac')
    ap.add_argument('--listen', type=int, help='TCP port to accept the SLIP link on')
    ap.add_argument('--serial', help='serial device for the SLIP link')
    ap.add_argument('--baud', type=int, default=19200)
    a = ap.parse_args()
    tun = open_tun(a.tun)

    if a.serial:
        fd = open_serial(a.serial, a.baud)
        log('SLIP on %s at %d baud' % (a.serial, a.baud))
        run(lambda: os.read(fd, 4096), lambda d: os.write(fd, d), fd, tun)
        return
    if not a.listen:
        sys.exit('need --listen or --serial')
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(('0.0.0.0', a.listen))
    srv.listen(1)
    log('waiting for the SLIP link on port %d' % a.listen)
    while True:
        conn, peer = srv.accept()
        log('link from %s:%d' % peer)
        try:
            run(lambda: conn.recv(4096), conn.sendall, conn.fileno(), tun)
        except OSError as e:
            log('link error: %s' % e)
        conn.close()


if __name__ == '__main__':
    main()
