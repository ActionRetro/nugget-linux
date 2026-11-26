#!/usr/bin/env python3
"""Convert a 1-bit PBM (P4) to PNG, scaled 2x, no dependencies."""
import sys, zlib, struct
src, dst = sys.argv[1], sys.argv[2]
d = open(src, 'rb').read()
parts = d.split(b'\n', 2)
w, h = map(int, parts[1].split())
bits = parts[2]
stride = (w + 7) // 8
rows = []
for y in range(h):
    r = bits[y * stride:(y + 1) * stride]
    px = bytearray()
    for byte in r:
        for b in range(7, -1, -1):
            v = 0 if (byte >> b) & 1 else 255   # PBM: 1 = black
            px += bytes([v, v])
    line = b'\0' + bytes(px)
    rows += [line, line]
raw = b''.join(rows)
def chunk(t, c): return struct.pack('>I', len(c)) + t + c + struct.pack('>I', zlib.crc32(t + c) & 0xffffffff)
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w * 2, h * 2, 8, 0, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
open(dst, 'wb').write(png)
