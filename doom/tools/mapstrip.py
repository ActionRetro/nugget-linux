#!/usr/bin/env python3
"""Doom64KB's maps WAD (big-endian, its own directory: a 16-bit size)
cut to the maps named -- the rest is room the Plus hasn't got.

  mapstrip.py IN OUT [MAP ...]     (default E1M1)"""
import struct
import sys


def main():
    src, dst = sys.argv[1], sys.argv[2]
    keep = set(sys.argv[3:]) or {'E1M1'}
    d = open(src, 'rb').read()
    ident, n, _, ofs = struct.unpack('>4shhi', d[:12])
    lumps, cur = [], None
    for i in range(n):
        pos, size, _, name = struct.unpack('>iHh8s', d[ofs + 16 * i:ofs + 16 * i + 16])
        name = name.rstrip(b'\0').decode('latin1')
        if size == 0 and name.startswith('E') and name[2:3] == 'M':
            cur = name
        if cur in keep:
            lumps.append((name, d[pos:pos + size]))
    body, dir_ = bytearray(), bytearray()
    for name, data in lumps:
        if len(body) & 1:
            body.append(0)          # (each lump on an even byte: the 68000's words)
        dir_ += struct.pack('>iHh8s', 12 + len(body), len(data), 0, name.encode('latin1'))
        body += data
    if len(body) & 1:
        body.append(0)
    open(dst, 'wb').write(struct.pack('>4shhi', ident, len(lumps), 0, 12 + len(body)) + body + dir_)
    sys.stderr.write('mapstrip: %d lumps, %d bytes\n' % (len(lumps), 12 + len(body) + len(dir_)))


if __name__ == '__main__':
    main()
