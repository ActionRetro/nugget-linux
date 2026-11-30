#!/usr/bin/env python3
"""mklisa.py: bootable 400K Lisa floppies (DiskCopy 4.2, for MAME and for
writing to real disks).

    mklisa.py BOOT.bin STAGE2.bin STREAM.bin OUT.dc42

Disk 1: sector 0 the boot block (tagged $AAAA), sectors 1-32 stage 2 (its
header gets the lengths and a build number), then the stream (gzip streams
and their total size, see stage2.c). If the stream doesn't fit, the rest
goes on disk 2 (OUT-2.dc42): sector 0 a header ("NuggetLisaDisk2", the
build number, its length), the rest from sector 1. Layout as in layout.h.
"""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkdc42  # noqa: E402

S2_SECTORS = 32
PAYLOAD_SECTOR = 1 + S2_SECTORS
S2_PAYLOAD_LEN, S2_PART2_LEN, S2_BUILD_ID = 16, 24, 28


def disk():
    return bytearray(mkdc42.SECTORS * 512), bytearray(mkdc42.SECTORS * 12)


def main():
    boot, s2, stream = (open(f, 'rb').read() for f in sys.argv[1:4])
    out = sys.argv[4]
    if len(boot) > 512:
        sys.exit('boot block: %d bytes, more than 512' % len(boot))
    if len(s2) > S2_SECTORS * 512:
        sys.exit('stage 2: %d bytes, more than %d' % (len(s2), S2_SECTORS * 512))
    if s2[:14] != b'NuggetLisaBoot':
        sys.exit('stage 2: no header')
    room1 = (mkdc42.SECTORS - PAYLOAD_SECTOR) * 512
    room2 = (mkdc42.SECTORS - 1) * 512
    part1, part2 = stream[:room1], stream[room1:]
    if len(part2) > room2:
        sys.exit('image: %d bytes, more than two disks hold (%d)' % (len(stream), room1 + room2))
    build = int(time.time()) & 0xffffffff
    s2 = bytearray(s2)
    s2[S2_PAYLOAD_LEN:S2_PAYLOAD_LEN + 4] = struct.pack('>I', len(part1))
    s2[S2_PART2_LEN:S2_PART2_LEN + 4] = struct.pack('>I', len(part2))
    s2[S2_BUILD_ID:S2_BUILD_ID + 4] = struct.pack('>I', build)
    data, tags = disk()
    data[:len(boot)] = boot
    data[512:512 + len(s2)] = s2
    data[PAYLOAD_SECTOR * 512:PAYLOAD_SECTOR * 512 + len(part1)] = part1
    tags[4:6] = b'\xaa\xaa'
    mkdc42.write(out, data, tags)
    print('wrote %s: %d bytes of the image' % (out, len(part1)))
    out2 = out[:-5] + '-2.dc42' if out.endswith('.dc42') else out + '-2'
    if part2:
        data, tags = disk()
        data[:24] = b'NuggetLisaDisk2\0' + struct.pack('>II', build, len(part2))
        data[512:512 + len(part2)] = part2
        mkdc42.write(out2, data, tags)
        print('wrote %s: %d bytes, %d free' % (out2, len(part2), room2 - len(part2)))
    elif os.path.exists(out2):
        os.unlink(out2)


main()
