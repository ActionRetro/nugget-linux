#!/usr/bin/env python3
"""mkdc42.py: a 400K Lisa floppy as a DiskCopy 4.2 image (MAME reads it,
tags and all), with a boot block.

    mkdc42.py BOOT.bin OUT.dc42 [PAYLOAD.bin]

BOOT.bin (at most 512 bytes) goes in sector 0, tagged as the Lisa boot ROM
wants it (tag bytes 4-5 $AAAA): the ROM loads it at $20000 and jumps there.
PAYLOAD.bin, if given, fills the sectors after it, in order.
"""
import struct
import sys

SECTORS = 800            # 400K: one side, 80 tracks
DATA, TAG = 512, 12


def checksum(b):
    s = 0
    for i in range(0, len(b), 2):
        s = (s + (b[i] << 8 | b[i + 1])) & 0xFFFFFFFF
        s = (s >> 1 | s << 31) & 0xFFFFFFFF
    return s


def write(path, data, tags):
    """data (800 sectors' worth) and tags as a DiskCopy 4.2 image"""
    name = b'Nugget Lisa'
    hdr = bytes([len(name)]) + name.ljust(63, b'\0')
    # (the tag checksum skips the first sector's 12 tag bytes)
    hdr += struct.pack('>IIIIBBH', len(data), len(tags), checksum(data),
                       checksum(tags[12:]), 0, 0x02, 0x0100)
    open(path, 'wb').write(hdr + data + tags)


def main():
    boot = open(sys.argv[1], 'rb').read()
    if len(boot) > DATA:
        sys.exit('boot block: %d bytes, more than %d' % (len(boot), DATA))
    payload = open(sys.argv[3], 'rb').read() if len(sys.argv) > 3 else b''
    data = bytearray(SECTORS * DATA)
    tags = bytearray(SECTORS * TAG)
    data[:len(boot)] = boot
    if len(payload) > len(data) - DATA:
        sys.exit('payload: %d bytes, more than the disk' % len(payload))
    data[DATA:DATA + len(payload)] = payload
    tags[4:6] = b'\xaa\xaa'                  # the boot block
    write(sys.argv[2], data, tags)


if __name__ == '__main__':
    main()
