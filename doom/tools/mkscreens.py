#!/usr/bin/env python3
"""The Mac Plus Doom's full-screen pictures -- the title, the help, the
intermission's map -- from a WAD of the player's own (DOOM1.WAD, or
Freedoom's): each lump (Doom's picture format, 320 x 200) drawn with its
PLAYPAL, scaled to the Plus's 480 x 320, and dithered to 1 bit (Floyd and
Steinberg: these stand still, and look best so). Out: the pictures one
after another, 60 bytes a row, 1 black (i_vplus.c's SCREENS.BIN).

  mkscreens.py WAD OUT [LUMP ...]     (default TITLEPIC HELP2 WIMAP0)"""
import struct
import sys

W, H = 480, 320


def lumps(path):
    d = open(path, 'rb').read()
    _, n, ofs = struct.unpack('<4sii', d[:12])
    out = {}
    for i in range(n):
        pos, size, name = struct.unpack('<ii8s', d[ofs + 16 * i:ofs + 16 * i + 16])
        out.setdefault(name.rstrip(b'\0').decode('latin1').upper(), d[pos:pos + size])
    return out


def picture(data):
    """Doom's picture format -> 320 x 200 palette indexes (0: none)"""
    w, h, lo, to = struct.unpack('<hhhh', data[:8])
    img = [[0] * 320 for _ in range(200)]
    for x in range(w):
        p = struct.unpack('<I', data[8 + 4 * x:12 + 4 * x])[0]
        while data[p] != 0xff:
            top, n = data[p], data[p + 1]
            for i in range(n):
                X, Y = x - lo, top + i - to
                if 0 <= X < 320 and 0 <= Y < 200:
                    img[Y][X] = data[p + 3 + i]
            p += n + 4
    return img


def main():
    wad, out = sys.argv[1], sys.argv[2]
    names = [a.upper() for a in sys.argv[3:]] or ['TITLEPIC', 'HELP2', 'WIMAP0']
    L = lumps(wad)
    pal = L['PLAYPAL'][:768]
    luma = [(pal[3 * i] * 30 + pal[3 * i + 1] * 59 + pal[3 * i + 2] * 11) / 100 / 255 for i in range(256)]
    blob = bytearray()
    for nm in names:
        if nm not in L:
            sys.exit('mkscreens: no %s in %s' % (nm, wad))
        img = picture(L[nm])
        # (scaled: each of the Plus's pixels the mean of the WAD's under it)
        g = [[0.0] * W for _ in range(H)]
        for y in range(H):
            y0, y1 = y * 200 / H, (y + 1) * 200 / H
            for x in range(W):
                x0, x1 = x * 320 / W, (x + 1) * 320 / W
                s = n = 0
                for yy in range(int(y0), min(199, int(y1 - 1e-9)) + 1):
                    for xx in range(int(x0), min(319, int(x1 - 1e-9)) + 1):
                        s += luma[img[yy][xx]]
                        n += 1
                g[y][x] = min(1.0, (s / n) * 1.25)	# (a little lighter: dots on white look darker)
        for y in range(H):			# (dithered: the error passed on)
            row = bytearray(W // 8)
            for x in range(W):
                v = g[y][x]
                b = 1.0 if v >= 0.5 else 0.0
                e = v - b
                if not b:
                    row[x >> 3] |= 0x80 >> (x & 7)
                if x + 1 < W:
                    g[y][x + 1] += e * 7 / 16
                if y + 1 < H:
                    if x > 0:
                        g[y + 1][x - 1] += e * 3 / 16
                    g[y + 1][x] += e * 5 / 16
                    if x + 1 < W:
                        g[y + 1][x + 1] += e * 1 / 16
            blob += row
    open(out, 'wb').write(blob)
    sys.stderr.write('mkscreens: %s, %d bytes\n' % (' '.join(names), len(blob)))


if __name__ == '__main__':
    main()
