#!/usr/bin/env python3
"""LisaQuest's pictures, for the Lisa: mkquestart.py ART_DIR > lisaquest_art.h

From the art in userland/nugapp/art/ (CREDITS.txt says whose): the hero
and the monsters, 32 x 32, squashed for the Lisa's tall pixels (2:3) to
32 x 22, a row of the result inked where most of what it covers was; the
terrain tiles, 16 x 16, a cell each: twice as wide, their 16 rows to 22
(32 x 22, square on the Lisa); the chest (gold) 16 x 11, a thing. Run by
hand when the art changes; the header is kept in the tree.
"""
import os
import struct
import sys
import zlib


def load(path):
    """8-bit RGB/RGBA/gray PNG, not interlaced -> w, h, rows of ink (0/1)"""
    d = open(path, 'rb').read()
    i, idat, w, h, ct = 8, b'', 0, 0, 0
    while i < len(d):
        n = struct.unpack('>I', d[i:i + 4])[0]
        t = d[i + 4:i + 8]
        if t == b'IHDR':
            w, h, bd, ct = struct.unpack('>IIBB', d[i + 8:i + 18])
            if bd != 8:
                sys.exit('mkquestart: %s: not 8 bits a channel' % path)
        elif t == b'IDAT':
            idat += d[i + 8:i + 8 + n]
        i += 12 + n
    bpp = {0: 1, 2: 3, 4: 2, 6: 4}[ct]
    raw = zlib.decompress(idat)
    s = w * bpp
    prev = bytearray(s)
    out = []
    for y in range(h):
        f = raw[y * (s + 1)]
        r = bytearray(raw[y * (s + 1) + 1:(y + 1) * (s + 1)])
        for x in range(s):
            a = r[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1:
                r[x] = (r[x] + a) & 255
            elif f == 2:
                r[x] = (r[x] + b) & 255
            elif f == 3:
                r[x] = (r[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                r[x] = (r[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = r
        row = []
        for x in range(w):
            px = r[x * bpp:(x + 1) * bpp]
            alpha = px[-1] if bpp in (2, 4) else 255
            gray = px[0] if bpp <= 2 else (px[0] + px[1] + px[2]) // 3
            row.append(1 if alpha > 128 and gray < 128 else 0)
        out.append(row)
    return w, h, out


def squash(rows, n):
    """len(rows) rows to n: a pixel inked if 45% or more of what it covers was"""
    h, out = len(rows), []
    for y in range(n):
        a, b = y * h / n, (y + 1) * h / n
        row = []
        for x in range(len(rows[0])):
            t = 0.0
            for sy in range(int(a), min(h, int(b) + 1)):
                lo, hi = max(a, sy), min(b, sy + 1)
                if hi > lo and rows[sy][x]:
                    t += hi - lo
            row.append(1 if t >= (b - a) * 0.45 else 0)
        out.append(row)
    return out


def words(row):
    """a row of pixels -> 16-bit words, the top bit leftmost"""
    return [int(''.join(map(str, row[i:i + 16])), 2) for i in range(0, len(row), 16)]


art = sys.argv[1]

# the tiles: (name, column, row) of the 8 x 8 grid of 16 x 16
TILES = [('FLOOR', 0, 0), ('CORR', 6, 0), ('WALL', 3, 0), ('DOOR', 1, 6),
         ('STAIRS', 6, 6), ('GOLD', 5, 7)]
# the creatures, in LisaQuest's order: the hero, then its monsters weakest first
MONS = ['HumanWarrior', 'Goblin', 'Skeleton', 'DarkElfSentry', 'OrcGrunt', 'Ghoul',
        'SkeletonKnight', 'Werewolf', 'Vampire', 'Owlbear', 'DrakeElder']

w, h, sheet = load(os.path.join(art, 'tileset_1bit.png'))
print('/* Made by mkquestart.py from userland/nugapp/art/ (CREDITS.txt): */')
print('/* tiles from "Tileset 1bit Color" by Clint Bellanger, CC-BY 3.0; */')
print('/* the creatures from the Doomsphere character set, CC0. */')
print()
print('enum { %s, QA_NTERR };' % ', '.join('QA_' + t[0] for t in TILES[:-1]))
print('#define QA_TH\t11\t\t/* a thing: 16 x QA_TH */')
print('static const unsigned short qa_gold[QA_TH] = {')
name, c, r = TILES[-1]
t = squash([row[c * 16:c * 16 + 16] for row in sheet[r * 16:r * 16 + 16]], 11)
print('\t' + ', '.join('0x%04x' % words(row)[0] for row in t))
print('};')
print('/* the terrain, a cell each: 32 x QA_MH */')
print('static const unsigned short qa_terr[QA_NTERR][22 * 2] = {')
for name, c, r in TILES[:-1]:
    t = [row[c * 16:c * 16 + 16] for row in sheet[r * 16:r * 16 + 16]]
    t = [[v for v in row for _ in (0, 1)] for row in t]	# twice as wide
    t = [t[(y * 16 + 8) // 22] for y in range(22)]		# 16 rows to 22: the nearest
    vals = [v for row in t for v in words(row)]
    print('\t{\t/* %s */' % name.lower())
    for i in range(0, len(vals), 8):
        print('\t\t' + ', '.join('0x%04x' % v for v in vals[i:i + 8]) + ',')
    print('\t},')
print('};')
print()
print('#define QA_NMONS\t%d\t\t/* the hero, then the monsters */' % len(MONS))
print('#define QA_MH\t22\t\t/* a creature: 32 x QA_MH */')
print('static const unsigned short qa_mon[QA_NMONS][QA_MH * 2] = {')
for name in MONS:
    w, h, px = load(os.path.join(art, 'doomsphere', name + '1.png'))
    if (w, h) != (32, 32):
        sys.exit('mkquestart: %s: not 32 x 32' % name)
    t = squash(px, 22)
    vals = [v for row in t for v in words(row)]
    print('\t{\t/* %s */' % name)
    for i in range(0, len(vals), 8):
        print('\t\t' + ', '.join('0x%04x' % v for v in vals[i:i + 8]) + ',')
    print('\t},')
print('};')
