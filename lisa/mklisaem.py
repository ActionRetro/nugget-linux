#!/usr/bin/env python3
"""A ProFile image as LisaEm 1.2.7 (RC4-2022.04.01) opens it: DiskCopy 4.2,
from ours (ESProFile's: 532-byte blocks, 20 tag bytes then 512 of data).

    python3 -I lisa/mklisaem.py IN.image OUT.dc42

LisaEm's ProFile (src/storage/profile.c, src/lib/libdc42): an 84-byte
header (the name's length and the name, the data's and the tags' sizes,
their checksums, two encoding bytes LisaEm doesn't check, then 01 00), all
the blocks' data (512 bytes each), then all their tags (20 bytes each).
LisaEm reads Lisa block b (below $F00000) from sector deinterleave5(b), so
each block is put there. Only its newer source opens a raw image as is.
"""
import struct
import sys

# LisaEm's deinterleave5 (profile.c): within each run of 32 blocks
DEINTERLEAVE5 = (0, 13, 10, 7, 4, 1, 14, 11, 8, 5, 2, 15, 12, 9, 6, 3,
                 16, 29, 26, 23, 20, 17, 30, 27, 24, 21, 18, 31, 28, 25, 22, 19)


def deinterleave5(b):
    return DEINTERLEAVE5[b & 31] + b - (b & 31)


def checksum(b, skip=0):
    """DiskCopy 4.2's: each big-endian word added, then rotated right"""
    s = 0
    for i in range(skip, len(b), 2):
        s = (s + (b[i] << 8 | b[i + 1])) & 0xffffffff
        s = (s >> 1 | (s & 1) << 31) & 0xffffffff
    return s


def main():
    src, out = sys.argv[1], sys.argv[2]
    raw = open(src, 'rb').read()
    if len(raw) % 532 or (len(raw) // 532) % 32:
        sys.exit('mklisaem: %s: not whole 532-byte blocks, in runs of 32' % src)
    n = len(raw) // 532
    data = bytearray(n * 512)
    tags = bytearray(n * 20)
    for b in range(n):
        s = deinterleave5(b)
        blk = raw[b * 532:(b + 1) * 532]
        tags[s * 20:(s + 1) * 20] = blk[:20]
        data[s * 512:(s + 1) * 512] = blk[20:]
    name = b'Nugget Linux'
    hdr = bytes([len(name)]) + name + bytes(63 - len(name))
    hdr += struct.pack('>IIII', len(data), len(tags), checksum(data), checksum(tags, 20))
    hdr += bytes([0x03, 0x96, 0x01, 0x00])
    with open(out, 'wb') as f:
        f.write(hdr + data + tags)
    print('mklisaem: %s: %d blocks' % (out, n))


if __name__ == '__main__':
    main()
