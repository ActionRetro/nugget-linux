#!/usr/bin/env python3
"""A WAD cut down for the Plus's Doom: only the levels named, and none of
the music, the PC speaker's sounds or the demos (the Plus plays none of
them) -- what's left goes to whd_gen.

  wadstrip.py IN.WAD OUT.WAD [MAP ...]     (MAP: E1M1 ...; default E1M1)
  -nosfx: the sound effects (DS*) gone too"""
import struct
import sys

MAPLUMPS = {'THINGS', 'LINEDEFS', 'SIDEDEFS', 'VERTEXES', 'SEGS', 'SSECTORS', 'NODES', 'SECTORS',
            'REJECT', 'BLOCKMAP'}


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    nosfx = '-nosfx' in sys.argv
    src, dst, keep = args[0], args[1], set(a.upper() for a in args[2:]) or {'E1M1'}
    d = open(src, 'rb').read()
    kind, n, dirofs = struct.unpack('<4sii', d[:12])
    lumps = []
    for i in range(n):
        pos, size, name = struct.unpack('<ii8s', d[dirofs + 16 * i:dirofs + 16 * i + 16])
        lumps.append((name.rstrip(b'\0').decode('latin1'), d[pos:pos + size]))
    out, skipping = [], False
    for name, data in lumps:
        is_map = len(name) == 4 and name[0] == 'E' and name[2] == 'M' or name.startswith('MAP')
        if is_map:
            skipping = name not in keep
        elif name not in MAPLUMPS:
            skipping = False
        if skipping:
            continue
        if name.startswith('D_') or name.startswith('DP') or name.startswith('DEMO'):
            continue
        if nosfx and name.startswith('DS'):
            continue
        out.append((name, data))
    body, dir_ = bytearray(), bytearray()
    for name, data in out:
        dir_ += struct.pack('<ii8s', 12 + len(body), len(data), name.encode('latin1'))
        body += data
    open(dst, 'wb').write(struct.pack('<4sii', kind, len(out), 12 + len(body)) + body + dir_)
    sys.stderr.write('wadstrip: %d of %d lumps, %d bytes\n' % (len(out), n, 12 + len(body) + len(dir_)))


if __name__ == '__main__':
    main()
