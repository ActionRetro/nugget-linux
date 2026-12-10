#!/usr/bin/env python3
"""Legend of Moof's pictures: mkmoofart.py ART_DIR > moof_art.h

ART_DIR: the dungeon packs (new-lisaquest/: the elf and its creatures,
walls, floors, props, pickups, weapons -- CC0; and Small Strangers'
monsters, monsters-enemies/sprites-alpha). Each picture is kept as its
4 shades (0 the lightest .. 3 black) and a mask, at the art's own size
(a tile 16 x 16): the game scales it for its screen as it starts (2 x 2
on the Plus, 3 x 2 on the Lisa, the shades as dither patterns there).
A frame bigger than a tile (the sword's swings, Dark Lord Klank) keeps its
offset from the tile it's drawn round. Run by hand when the art changes;
the header is kept in the tree.
"""
import os
import struct
import sys
import zlib


def load(path):
    """an 8-bit RGBA/RGB PNG, not interlaced -> w, h, rows of (r, g, b, a)"""
    d = open(path, 'rb').read()
    i, idat, w, h, ct, plte, trns = 8, b'', 0, 0, 0, None, None
    while i < len(d):
        n = struct.unpack('>I', d[i:i + 4])[0]
        t = d[i + 4:i + 8]
        if t == b'IHDR':
            w, h, bd, ct = struct.unpack('>IIBB', d[i + 8:i + 18])
            if bd != 8:
                sys.exit('mkquestart: %s: not 8 bits a channel' % path)
        elif t == b'PLTE':
            plte = d[i + 8:i + 8 + n]
        elif t == b'tRNS':
            trns = d[i + 8:i + 8 + n]
        elif t == b'IDAT':
            idat += d[i + 8:i + 8 + n]
        i += 12 + n
    raw = zlib.decompress(idat)
    bpp = {6: 4, 2: 3, 0: 1, 4: 2, 3: 1}[ct]
    stride = w * bpp
    rows, prev, p = [], bytearray(stride), 0
    for y in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1:
                line[x] = (line[x] + a) & 255
            elif f == 2:
                line[x] = (line[x] + b) & 255
            elif f == 3:
                line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if pa <= pb and pa <= pc else b if pb <= pc else c
                line[x] = (line[x] + pr) & 255
        prev = line
        px = []
        for x in range(w):
            q = line[x * bpp:x * bpp + bpp]
            if ct == 6:
                px.append(tuple(q))
            elif ct == 2:
                px.append((q[0], q[1], q[2], 255))
            elif ct == 3:
                k = q[0]
                al = trns[k] if trns and k < len(trns) else 255
                px.append((plte[3 * k], plte[3 * k + 1], plte[3 * k + 2], al))
            else:
                px.append((q[0], q[0], q[0], 255 if bpp == 1 else q[1]))
        rows.append(px)
    return w, h, rows


sheets = {}


def sheet(name):
    if name not in sheets:
        sheets[name] = load(os.path.join(ART, name))
    return sheets[name]


def shade(p):
    """a pixel -> 0..3 (the lightest .. black), or None (clear: alpha, or
    Small Strangers' green key)"""
    r, g, b, a = p
    if a < 128 or (r, g, b) == (0x65, 0xff, 0x00):
        return None
    lum = (r * 30 + g * 59 + b * 11) // 100
    return 0 if lum >= 180 else 1 if lum >= 130 else 2 if lum >= 75 else 3


frames = []          # (name, ox, oy, w, h, pixels: rows of shade/None)


def grab(name, sh, x, y, w=16, h=16, ox=0, oy=0, crop=False, flip=False, rot=0):
    W, H, rows = sheet(sh)
    px = [[shade(rows[y + j][x + i]) for i in range(w)] for j in range(h)]
    if flip:
        px = [r[::-1] for r in px]
    if rot == 1:                   # (a quarter turn clockwise: right becomes down)
        px = [[px[h - 1 - i][j] for i in range(h)] for j in range(w)]
        w, h = h, w
    elif rot == -1:                # (and the other way: right becomes up)
        px = [[px[i][w - 1 - j] for i in range(h)] for j in range(w)]
        w, h = h, w
    if crop:                       # (to what's drawn: its offset kept)
        ys = [j for j in range(h) if any(v is not None for v in px[j])]
        xs = [i for i in range(w) if any(px[j][i] is not None for j in range(h))]
        if not ys:
            ys, xs = [0], [0]
        x0, x1, y0, y1 = min(xs), max(xs) + 1, min(ys), max(ys) + 1
        px = [r[x0:x1] for r in px[y0:y1]]
        ox, oy, w, h = ox + x0, oy + y0, x1 - x0, y1 - y0
    frames.append((name, ox, oy, w, h, px))


def cells(name, sh, row, n, col=0):
    for k in range(n):
        grab('%s%d' % (name, k), sh, (col + k) * 16, row * 16)


def drawn(name, art, pal):
    """a picture of Legend of Moof's own: rows of characters, pal maps each to
    a shade (or None, clear)"""
    h = len(art)
    w = max(len(r) for r in art)
    px = [[pal.get(r[i] if i < len(r) else '.') for i in range(w)] for r in art]
    frames.append((name, (16 - w) // 2, 16 - h if h > 16 else 0, w, h, px))


ART = sys.argv[1] if len(sys.argv) > 1 else 'new-lisaquest'
E = 'characters/main/elf.png'
# -- the hero: rows in pairs, A and B its two facings
cells('HWALKA', E, 0, 3)
cells('HWALKB', E, 1, 3)
cells('HATKA', E, 2, 4)
cells('HATKB', E, 3, 4)
cells('HHURTA', E, 4, 5)
cells('HHURTB', E, 5, 5)
cells('HDIEA', E, 6, 3)
cells('HDIEB', E, 7, 3)
grab('HFRONT', E, 0, 128)
grab('HBACK', E, 16, 128)
for k in range(3):                 # (a puff: the dead, the gone)
    grab('PUFF%d' % k, E, 48 + 16 * k, 128)
# -- the sword's swings, round the hero (its tile at 16, 16 of each 48):
# left, down, right, up; and the bow's
W = 'weapons_and_projectiles/weapons_animated.png'
for d, nm in enumerate('LDRU'):
    for k in range(5):
        grab('SW%s%d' % (nm, k), W, k * 48, d * 48, 48, 48, -16, -16, crop=True)
grab('BWD0', W, 0, 5 * 48, 48, 48, -16, -16, crop=True)	# (the bow, found: its picture)
# -- the creatures: rat, slime, bat (rows in pairs, A and B)
for nm in ('rat', 'slime', 'bat'):
    S = 'characters/enemies/%s.png' % nm
    N = nm.upper()
    nidle = 3 if nm == 'bat' else 2
    cells(N + 'IA', S, 0, nidle)
    cells(N + 'IB', S, 1, nidle)
    nmov = 2 if nm == 'bat' else 3
    cells(N + 'MA', S, 2, nmov)
    cells(N + 'MB', S, 3, nmov)
    cells(N + 'DA', S, 4, 4)
    cells(N + 'DB', S, 5, 4)
# -- Small Strangers: front 0 1, back 0 1, right 0 1
STR = ['bristleback', 'cinderbat', 'coilroot', 'cowlwisp', 'hollowhelm', 'kilnkin',
       'miretoad', 'mossbell', 'reedmaw', 'shaleclaw', 'sporecap', 'wickwing']
for nm in STR:
    S = 'monsters-enemies/sprites-alpha/%s.png' % nm
    for k in range(6):
        grab('%s%d' % (nm.upper(), k), S, k * 16, 0)
# -- walls: the ring of 4 x 4 (corners, runs, a doorway each side, the
# doorways' plugs)
WL = 'grounds_and_walls/walls.png'
for nm, (c, r) in [('WDT', (11, 0)), ('WT', (12, 0)),
                   ('WL', (10, 1)), ('WDR', (13, 1)), ('WDL', (10, 2)), ('WR', (13, 2)),
                   ('WB', (11, 3)), ('WDB', (12, 3))]:
    grab(nm, WL, c * 16, r * 16)
# the corners: mitered, as the pack's own are -- the top (or bottom) run on
# one side of the diagonal, the side's on the other
run = {f[0]: f[5] for f in frames if f[0] in ('WT', 'WB', 'WL', 'WR')}
for nm, a, b, pick in (('WTL', 'WT', 'WL', lambda x, y: x >= y),
                       ('WTR', 'WT', 'WR', lambda x, y: 15 - x >= y),
                       ('WBL', 'WB', 'WL', lambda x, y: x >= 15 - y),
                       ('WBR', 'WB', 'WR', lambda x, y: x <= y)):
    px = [[run[a][y][x] if pick(x, y) else run[b][y][x] for x in range(16)] for y in range(16)]
    frames.append((nm, 0, 0, 16, 16, px))
# -- floors: the lightest of the grounds (the floor, and a few marked)
G = 'grounds_and_walls/grounds.png'
gw, gh, grows = sheet(G)
cand = []
for r in range(gh // 16):
    for c in range(gw // 16):
        px = [shade(grows[r * 16 + j][c * 16 + i]) for j in range(16) for i in range(16)]
        if None in px:
            continue
        cand.append((px.count(0), sum(1 for v in px if v), c, r))
cand.sort(key=lambda t: (-t[0], t[1]))
plain = cand[0]
grab('FLOOR', G, plain[2] * 16, plain[3] * 16)
marks = [t for t in cand if t[0] >= 180 and t[1] > plain[1] + 6][:3]
for k, t in enumerate(marks):
    grab('FLOORX%d' % k, G, t[2] * 16, t[3] * 16)
while k < 2:
    k += 1
    grab('FLOORX%d' % k, G, plain[2] * 16, plain[3] * 16)
# -- props
P = 'props/props.png'
for nm, (c, r) in [('STAIRS', (0, 0)), ('POT', (0, 1)), ('JAR', (3, 1)), ('ROCK', (0, 2)),
                   ('ROCK2', (1, 2)), ('BOULDER', (0, 4)), ('CRATE', (1, 5)),
                   ('BARV', (5, 2)), ('BARH', (6, 2))]:
    grab(nm, P, c * 16, r * 16)
A = 'props/animated_props.png'
cells('BRAZ', A, 7, 4)
cells('CHEST', A, 0, 3, col=4)
cells('COINS', A, 0, 4, col=7)
cells('ORB', A, 0, 4)
# -- pickups (each 4 frames)
I = 'props/pickup_items_animated.png'
cells('KEY', I, 1, 4)
cells('POTION', I, 2, 4)
cells('HEART', I, 4, 4)
cells('HALF', I, 5, 4)
cells('GEM', I, 7, 4)
# -- projectiles
J = 'weapons_and_projectiles/projectiles_animated.png'
grab('ARROWH', J, 0, 0, crop=True)
grab('ARROWD', J, 0, 0, crop=True, rot=1)     # (shot down, and up: the same, turned)
grab('ARROWU', J, 0, 0, crop=True, rot=-1)
cells('BONE', J, 1, 4)
cells('FIRE', J, 2, 3)
cells('AXE', J, 3, 4)
# -- Legend of Moof's own: Moof, the heart container, and Dark Lord
# Klank (2 frames, 32 x 32, its tile its feet's middle)
drawn('MOOF', [		# Moof, the famous dog wizard: his hat, his ears, his robe
    ".......33.......",
    "......3113......",
    ".....311213.....",
    "....31111113....",
    "..333333333333..",
    ".333000000003 3.",
    "3330030000300333",
    "3330000000000333",
    ".33000033000033.",
    "..300033330003..",
    "...3000000003...",
    "...3322222233...",
    "..322222222223..",
    "..322221122223..",
    "..322222222223..",
    "...3333..3333...",
], {'.': None, ' ': 3, '0': 0, '1': 1, '2': 2, '3': 3})
drawn('BIGHEART', [
    "................",
    "..3333....3333..",
    ".300003..300003.",
    "30011003300110 3",
    "3001100000011003",
    "3011111001111103",
    "3011111111111103",
    "3011111111111103",
    ".30111111111103.",
    "..301111111103..",
    "...3011111103...",
    "....30111103....",
    ".....301103.....",
    "......3003......",
    ".......33.......",
    "................",
], {'.': None, ' ': 3, '0': 0, '1': 2, '3': 3})
KLANK = [
    "................................",
    "..........33........33..........",
    ".........3113......3113.........",
    "........31113......31113........",
    ".......311113333333311113.......",
    "......3111133222222331111 3.....",
    ".....311113322222222331111 3....",
    "....31111132200222200231111 3...",
    "...3111113220330330322311113....",
    "..31111132220000000022231111 3..",
    ".311111322222333333222223111113.",
    ".311113222222200002222222311113.",
    "3111113222222033330222222311111 3",
    "311113222222220000222222223111113",
    "31113222222222222222222222231113.",
    "3113222222222111111222222222313..",
    "313222222221111111111222222223...",
    "33222222211110000001111222222 3..",
    ".3222222111000000000011122222 3..",
    ".322222211000011110000112222223..",
    "..3222221100011111100011222223...",
    "..3222221100011111100011222223...",
    "...322222110000000000112222223...",
    "...3222222111000000111222222 3...",
    "....322222221111111122222222 3...",
    "....3322222222222222222222233....",
    ".....3322222222222222222233......",
    "......332222333333332222 33......",
    ".....3222233........3322223......",
    "....322223............322223.....",
    "...33333................33333....",
    "................................",
]
KLANK = [r.replace(' ', '3')[:32].ljust(32, '.') for r in KLANK]
KLANK2 = [r.replace('0000000000', '0033003300') if i in (21, 22) else r
           for i, r in enumerate(KLANK)]
pal = {'.': None, '0': 0, '1': 1, '2': 2, '3': 3}
for nm, art in (('KLANK0', KLANK), ('KLANK1', KLANK2)):
    px = [[pal[c] for c in r] for r in art]
    frames.append((nm, -8, -16, 32, 32, px))

# -- the effects (pots bursting, a weapon's hits): mkmooffx.py's
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkmooffx                    # noqa: E402
frames += mkmooffx.effects()

# -- out
out = []
pix = bytearray()
for name, ox, oy, w, h, px in frames:
    off = len(pix)
    bw = (w + 3) // 4
    for r in px:                   # the shades: 2 bits a pixel, 4 a byte
        for i in range(bw):
            v = 0
            for k in range(4):
                x = i * 4 + k
                s = r[x] if x < w and r[x] is not None else 0
                v = v << 2 | s
            pix.append(v)
    mw = (w + 7) // 8
    for r in px:                   # the mask: a bit a pixel, 1 drawn
        for i in range(mw):
            v = 0
            for k in range(8):
                x = i * 8 + k
                v = v << 1 | (1 if x < w and r[x] is not None else 0)
            pix.append(v)
    out.append((name, ox, oy, w, h, off))

print('/* moof_art.h: made by mkmoofart.py from the dungeon packs in')
print(' * new-lisaquest (CC0) and Small Strangers (its license: use in a game,')
print(' * no credit asked); Moof, the heart container and Dark Lord Klank')
print(' * drawn for Legend of Moof. Each frame: its shades, 2 bits a pixel')
print(' * (0 the lightest .. 3 black), then its mask, a bit a pixel. */')
print()
print('enum {')
for k, f in enumerate(out):
    print('\tF_%s,' % f[0])
print('\tQA_NFRAMES')
print('};')
print()
print('static const struct qa_frame {')
print('\tsigned char ox, oy;\t/* (from the tile it\'s drawn on) */')
print('\tunsigned char w, h;')
print('\tunsigned short off;\t/* (in qa_pix) */')
print('} qa_frame[QA_NFRAMES] = {')
for name, ox, oy, w, h, off in out:
    print('\t{ %d, %d, %d, %d, %d },\t/* %s */' % (ox, oy, w, h, off, name))
print('};')
print()
print('static const unsigned char qa_pix[%d] = {' % len(pix))
for i in range(0, len(pix), 16):
    print('\t' + ', '.join('0x%02x' % b for b in pix[i:i + 16]) + ',')
print('};')
