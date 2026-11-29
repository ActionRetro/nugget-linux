#!/usr/bin/env python3
"""mklisa.py: a bootable 400K Lisa floppy (DiskCopy 4.2, for MAME and for
writing to a real disk).

    mklisa.py BOOT.bin STAGE2.bin STREAM.bin OUT.dc42

Sector 0 is the boot block (tagged $AAAA), sectors 1-32 stage 2 (its header
gets the stream's length), then the stream: gzip streams and their total
size (see stage2.c). Layout as in layout.h.
"""
import struct
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkdc42  # noqa: E402

S2_SECTORS = 32
PAYLOAD_SECTOR = 1 + S2_SECTORS
S2_PAYLOAD_LEN = 16


def main():
    boot, s2, stream = (open(f, 'rb').read() for f in sys.argv[1:4])
    if len(boot) > 512:
        sys.exit('boot block: %d bytes, more than 512' % len(boot))
    if len(s2) > S2_SECTORS * 512:
        sys.exit('stage 2: %d bytes, more than %d' % (len(s2), S2_SECTORS * 512))
    if s2[:14] != b'NuggetLisaBoot':
        sys.exit('stage 2: no header')
    room = (mkdc42.SECTORS - PAYLOAD_SECTOR) * 512
    if len(stream) > room:
        sys.exit('image: %d bytes, more than the %d a disk has room for' % (len(stream), room))
    s2 = bytearray(s2)
    s2[S2_PAYLOAD_LEN:S2_PAYLOAD_LEN + 4] = struct.pack('>I', len(stream))
    data = bytearray(mkdc42.SECTORS * 512)
    tags = bytearray(mkdc42.SECTORS * 12)
    data[:len(boot)] = boot
    data[512:512 + len(s2)] = s2
    data[PAYLOAD_SECTOR * 512:PAYLOAD_SECTOR * 512 + len(stream)] = stream
    tags[4:6] = b'\xaa\xaa'
    mkdc42.write(sys.argv[4], data, tags)
    print('wrote %s: image %d bytes, %d free' % (sys.argv[4], len(stream), room - len(stream)))


main()
