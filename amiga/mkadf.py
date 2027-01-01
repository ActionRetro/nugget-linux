#!/usr/bin/env python3
"""The boot floppy (an 880 KB .adf) from amiga/build's pieces.

  mkadf.py OUT.adf [--cmdline "a500.lace ..."]
  mkadf.py --hd DIR [...]       the hard disk's two files instead (mkhdf.sh)

Sectors 0-1 the boot block, then stage 2 (STAGE2_MAX bytes), then the
kernel's and the root's gzip streams.
"""
import argparse, os, struct

B = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'build')
STAGE2_MAX = 0x6000
DISK = 1760 * 512


def rd(n):
    return open(os.path.join(B, n), 'rb').read()


def stage2(base, cmdline, packed=True):
    """stage 2 with its info filled in, for streams from byte base on (packed,
    for a floppy; a hard disk has the room, and the 68000 is slow at it)."""
    s = bytearray(rd('stage2.bin'))
    k, r = (rd('kernel.gz'), rd('root.gz')) if packed else (rd('kernel.bin'), rd('root.romfs'))
    i = s.index(b'NugInfo\0')
    struct.pack_into('>6I', s, i + 8, base, len(k), int(rd('kernel.mem')),
                     base + len(k), len(r), len(rd('root.romfs')))
    c = cmdline.encode()
    assert len(c) < 128, 'the command line: 127 characters at most'
    s[i + 32:i + 32 + len(c)] = c
    return bytes(s).ljust(STAGE2_MAX, b'\0') + k + r


def bootblock():
    b = bytearray(rd('boot.bin'))
    assert len(b) == 1024
    b[504:512] = b'NUGBOOT\0'        # (pfs knows the system's own disk by it)
    b[4:8] = bytes(4)
    s = 0
    for (w,) in struct.iter_unpack('>I', bytes(b)):
        s += w
        if s > 0xffffffff:
            s = (s + 1) & 0xffffffff
    struct.pack_into('>I', b, 4, s ^ 0xffffffff)
    return bytes(b)


def program(code):
    """an AmigaDOS program of position-independent code: one hunk."""
    n = (len(code) + 3) // 4
    return struct.pack('>8I', 0x3F3, 0, 1, 0, 0, n, 0x3E9, n) + code.ljust(4 * n, b'\0') + struct.pack('>I', 0x3F2)


if __name__ == '__main__':
    a = argparse.ArgumentParser()
    a.add_argument('out', nargs='?')
    a.add_argument('--hd')
    a.add_argument('--cmdline', default='')
    a = a.parse_args()
    if a.hd:
        open(os.path.join(a.hd, 'Amiget'), 'wb').write(program(rd('amiget.bin')))
        open(os.path.join(a.hd, 'Amiget.sys'), 'wb').write(stage2(STAGE2_MAX, a.cmdline, False))
        raise SystemExit
    d = bootblock() + stage2(1024 + STAGE2_MAX, a.cmdline)
    if len(d) > DISK:
        raise SystemExit('mkadf: %d bytes too many for a floppy' % (len(d) - DISK))
    open(a.out, 'wb').write(d.ljust(DISK, b'\0'))
    print('%s: %d KB used, %d KB free' % (a.out, len(d) // 1024, (DISK - len(d)) // 1024))
