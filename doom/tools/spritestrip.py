#!/usr/bin/env python3
"""Doom64KB's graphics WAD (big-endian, its own directory: a 16-bit size)
with the sprites never drawn here emptied: their lumps kept (every lump
number, which its SPRITES table holds, the same) at no size.

  spritestrip.py IN OUT PREFIX ...

A sprite's read only when it's drawn, so a prefix (its 4 letters) can go
when none of its things is in the maps the Plus has -- E1M1, E1M7 (the
demo's): BOSS and BAL7 (the Baron, E1M8's) -- or can be seen: PLAY (the
player's own, drawn only for other players)."""
import struct
import sys


def main():
    src, dst, drop = sys.argv[1], sys.argv[2], tuple(sys.argv[3:])
    d = open(src, 'rb').read()
    ident, n, _, ofs = struct.unpack('>4shhi', d[:12])
    body, dir_, sect = b'', b'', None
    moved = {}		# (lumps sharing their bytes, as rotations do: still one copy)
    gone = set()	# (the bytes of sprites emptied)
    for i in range(n):
        pos, size, pad, name = struct.unpack('>iHh8s', d[ofs + 16 * i:ofs + 16 * i + 16])
        nm = name.rstrip(b'\0').decode('latin1')
        if nm.endswith('_START'):
            sect = nm[:-6]
        elif nm.endswith('_END'):
            sect = None
        if sect == 'S' and nm.startswith(drop):
            gone.add((pos, size))
            dir_ += struct.pack('>iHh8s', 12 + len(body), 0, pad, name)
            continue
        if size and (pos, size) in moved:
            dir_ += struct.pack('>iHh8s', moved[pos, size], size, pad, name)
            continue
        moved[pos, size] = 12 + len(body)
        dir_ += struct.pack('>iHh8s', 12 + len(body), size, pad, name)
        body += d[pos:pos + size] + b'\0' * (-size % 4)	# (each lump 4-aligned, as it was)
    saved = sum(sz for p, sz in gone if (p, sz) not in moved)
    open(dst, 'wb').write(struct.pack('>4shhi', ident, n, 0, 12 + len(body)) + body + dir_)
    print('%s: %d bytes of sprites emptied, %d -> %d' % (dst, saved, len(d), 12 + len(body) + len(dir_)))


if __name__ == '__main__':
    main()
