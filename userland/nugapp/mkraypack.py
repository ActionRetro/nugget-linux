#!/usr/bin/env python3
"""Time Guy 3D's art packed (raycast.c's raypack.h): the walls (raytex.h's
tex), the sprites (raysprites.h's spr_data, and its tables of where each
column is), the faces (face_bits) and the guns (gun_bm's), LZ-packed, to
be unpacked at the start into pieces of their own.

Built in, unpacked, they made the program 218 KB -- one block of 256 KB to
start it, seldom free after another game had run ("not enough memory").
Packed, it's under 128 KB; and the art, unpacked, is in pieces of 4 KB
(each wall) and less than 16 KB (the sprites), which fit between what's
there.

The packing (raycast.c's unpack): a flag byte, then 8 things, its bits
high first: 1, a byte as it is; 0, two bytes -- the 12 bits of how far back
(1 to 4096) less 1, then 4 bits of how long (3 to 18) less 3.

  mkraypack.py raytex.h raysprites.h > raypack.h"""
import re
import sys

WIN = 4096
MINM, MAXM = 3, 18


def values(src, name):
    m = re.search(r'\b' + name + r'\b[^=;]*=\s*\{(.*?)\};', src, re.S)
    if not m:
        sys.exit('mkraypack: no %s' % name)
    body = re.sub(r'/\*.*?\*/', '', m.group(1), flags=re.S)
    return [int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\d+', body)]


def array(src, name):
    return bytes(v & 0xff for v in values(src, name))


def array16(src, name):          # (16 bits each, as the 68000 keeps them: high first)
    return b''.join(bytes((v >> 8 & 0xff, v & 0xff)) for v in values(src, name))


def pack(data):
    """(the longest match of the last 1024 places with these 3 bytes; and
    a byte as it is first, if the next place has a longer one -- lazily)"""
    heads = {}                     # 3 bytes: where they were (the latest last)
    n = len(data)

    def longest(i):
        best_len, best_off = 0, 0
        if i + MINM <= n:
            for p in reversed(heads.get(data[i:i + 3], [])[-1024:]):
                if i - p > WIN:
                    break
                k = 3
                while k < MAXM and i + k < n and data[p + k] == data[i + k]:
                    k += 1
                if k > best_len:
                    best_len, best_off = k, i - p
                    if k == MAXM:
                        break
        return best_len, best_off

    def seen(j0, j1):
        for j in range(j0, min(j1, n - 2)):
            heads.setdefault(data[j:j + 3], []).append(j)

    items, i = [], 0
    while i < n:
        k, d = longest(i)
        if MINM <= k < MAXM:
            seen(i, i + 1)
            k2, _ = longest(i + 1)
            if k2 > k + 1:
                items.append(data[i])
                i += 1
                continue
            seen(i + 1, i + k)
        elif k >= MINM:
            seen(i, i + k)
        if k >= MINM:
            items.append((d, k))
            i += k
        else:
            seen(i, i + 1)
            items.append(data[i])
            i += 1
    out = bytearray()
    for g in range(0, len(items), 8):
        flags, body = 0, bytearray()
        for bit, t in enumerate(items[g:g + 8]):
            if isinstance(t, int):
                flags |= 0x80 >> bit
                body.append(t)
            else:
                d, k = t[0] - 1, t[1]
                body += bytes((d >> 4, ((d & 15) << 4) | (k - MINM)))
        out.append(flags)
        out += body
    return bytes(out)


def unpack(z, n):                  # (a check: as raycast.c's)
    out = bytearray()
    i = 0
    while len(out) < n:
        flags = z[i]
        i += 1
        for bit in range(8):
            if len(out) >= n:
                break
            if flags & (0x80 >> bit):
                out.append(z[i])
                i += 1
            else:
                d = (z[i] << 4 | z[i + 1] >> 4) + 1
                k = (z[i + 1] & 15) + MINM
                i += 2
                for _ in range(k):
                    out.append(out[-d])
    return bytes(out)


def emit(name, data):
    z = pack(data)
    if unpack(z, len(data)) != data:
        sys.exit('mkraypack: %s does not unpack' % name)
    print('#define %s_LEN\t%d\t/* (unpacked; packed %d) */' % (name.upper(), len(data), len(z)))
    print('static const unsigned char %s_z[%d] = {' % (name, len(z)))
    for k in range(0, len(z), 24):
        print('\t' + ','.join(str(b) for b in z[k:k + 24]) + ',')
    print('};')


def main():
    tex_h, spr_h = open(sys.argv[1]).read(), open(sys.argv[2]).read()
    print('/* raypack.h: made by mkraypack.py from raytex.h and raysprites.h -- don\'t edit */')
    emit('tex', array(tex_h, 'tex'))
    emit('spr', array(spr_h, 'spr_data'))
    emit('face', array(spr_h, 'face_bits'))
    # the sprites' columns: where each is (each the step from the one
    # before: steadier, it packs to two thirds), its first row, its last's
    # next
    off, prev, steps = values(spr_h, 'spr_off'), 0, []
    for v in off:
        steps.append((v - prev) & 0xffff)
        prev = v
    emit('sprtab', b''.join(bytes((v >> 8, v & 0xff)) for v in steps) +
         array(spr_h, 'spr_y0') + array(spr_h, 'spr_y1'))
    # the guns' pictures, in gun_bm's order (weapon, firing, bits and mask),
    # and how long each is
    m = re.search(r'gun_bm\[4\]\[2\]\[2\]\s*=\s*\{(.*?)\};', spr_h, re.S)
    names = re.findall(r'gun_\w+_\d[bm]', m.group(1))
    guns = [array(spr_h, n) for n in names]
    print('static const unsigned short gun_len[%d] = { %s };' % (len(guns), ', '.join(str(len(g)) for g in guns)))
    emit('gun', b''.join(guns))


if __name__ == '__main__':
    main()
