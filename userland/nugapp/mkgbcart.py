#!/usr/bin/env python3
"""Great Borrow Car 6's pictures: mkgbcart.py ART_DIR > gbc_art.h

ART_DIR: the game's art ("Great Borrow Car 6/": bk_cars1.a.png, the cars,
CC0). Needs Pillow (python3 -m pip install pillow). Each car turned to 16
headings (0 up, clockwise, a sixteenth of a turn each), shrunk to the
Plus's screen (a car some 15 x 26 pixels), its colors made 4 grays and
the grays dither patterns, a pixel's black line round it so it shows on
the road. The people are drawn here: 8 headings, 2 steps each. Each frame
is its ink (1 black) and its mask (1 drawn), a byte to 8 pixels, and its
place from the thing's middle. Run by hand when the art changes; the
header is kept in the tree.
"""
import math
import os
import sys

from PIL import Image, ImageDraw

ART = sys.argv[1] if len(sys.argv) > 1 else 'Great Borrow Car 6'
SCALE = 0.285

# the cars: their box on the sheet, and what the game calls each
CARS = [
    ((67, 17, 114, 108), 'Suspicious SUV'),
    ((130, 16, 178, 109), 'Police Car (on loan)'),
    ((190, 16, 238, 113), 'Ambulance (sorry)'),
    ((247, 20, 299, 112), 'Red Pickup'),
    ((308, 20, 360, 112), 'Blue Pickup'),
    ((367, 20, 419, 112), 'Yellow Pickup'),
    ((65, 120, 116, 219), 'Taxi (meter running)'),
    ((127, 120, 178, 219), 'Pink Comet'),
    ((247, 123, 299, 215), 'White Sedan'),
    ((367, 123, 419, 215), 'Gray Sedan'),
    ((124, 226, 179, 329), 'Delivery Van'),
    ((65, 346, 110, 432), 'Banana Muscle'),
    ((122, 346, 167, 432), 'Cherry Muscle'),
    ((72, 446, 123, 542), 'Red Rocket'),
    ((137, 446, 188, 542), 'Blue Bolt'),
    ((426, 21, 486, 158), 'Fire Truck'),
    ((7, 16, 59, 151), 'Black Limo'),
]

DITH = {0: lambda x, y: 0, 1: lambda x, y: (x & 1) == 0 and (y & 1) == 0,
        2: lambda x, y: (x + y) & 1 == 0, 3: lambda x, y: 1}


def shade(r, g, b):
    lum = (r * 30 + g * 59 + b * 11) // 100
    return 0 if lum >= 185 else 1 if lum >= 125 else 2 if lum >= 60 else 3


frames = []        # (name, ox, oy, w, h, rows of (ink, mask))


def to_frame(name, im, outline=True):
    """an RGBA picture (its middle the thing's) -> a frame"""
    w, h = im.size
    px = im.load()
    mask = [[px[x, y][3] > 110 for x in range(w)] for y in range(h)]
    ink = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if mask[y][x]:
                r, g, b, a = px[x, y]
                ink[y][x] = 1 if DITH[shade(r, g, b)](x, y) else 0
    if outline:                    # (a pixel's black round it)
        W, H = w + 2, h + 2
        m2 = [[False] * W for _ in range(H)]
        i2 = [[0] * W for _ in range(H)]
        for y in range(h):
            for x in range(w):
                m2[y + 1][x + 1] = mask[y][x]
                i2[y + 1][x + 1] = ink[y][x]
        out = [[m2[y][x] or any(0 <= y + dy < H and 0 <= x + dx < W and m2[y + dy][x + dx]
                                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
                for x in range(W)] for y in range(H)]
        for y in range(H):
            for x in range(W):
                if out[y][x] and not m2[y][x]:
                    i2[y][x] = 1
        mask, ink, w, h = out, i2, W, H
    ys = [y for y in range(h) if any(mask[y])]
    xs = [x for x in range(w) if any(mask[y][x] for y in range(h))]
    x0, x1, y0, y1 = min(xs), max(xs) + 1, min(ys), max(ys) + 1
    rows = [([ink[y][x] for x in range(x0, x1)], [mask[y][x] for x in range(x0, x1)])
            for y in range(y0, y1)]
    frames.append((name, x0 - w // 2, y0 - h // 2, x1 - x0, y1 - y0, rows))


sheet = Image.open(os.path.join(ART, 'bk_cars1.a.png')).convert('RGBA')
for k, (box, nm) in enumerate(CARS):
    car = sheet.crop(box)
    big = car.resize((car.width * 2, car.height * 2), Image.BICUBIC)
    for a in range(16):
        r = big.rotate(-a * 22.5, resample=Image.BICUBIC, expand=True)
        r = r.resize((max(1, round(r.width * SCALE / 2)), max(1, round(r.height * SCALE / 2))),
                     Image.LANCZOS)
        to_frame('CAR%d_%d' % (k, a), r)


def person(shirt, hat, step, ang):
    """a person from above, facing up, at 4 x, turned to ang degrees"""
    S = 48
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    c = S // 2
    lg = 6 if step else -6         # (the legs, a step)
    d.rectangle((c - 9, c - 2 + lg, c - 3, c + 10 + lg), fill=(40, 40, 40, 255))
    d.rectangle((c + 3, c - 2 - lg, c + 9, c + 10 - lg), fill=(40, 40, 40, 255))
    d.ellipse((c - 16, c - 7, c + 16, c + 7), fill=shirt)          # shoulders
    d.ellipse((c - 18, c - 4 - lg // 2, c - 12, c + 8 - lg // 2), fill=shirt)  # arms
    d.ellipse((c + 12, c - 4 + lg // 2, c + 18, c + 8 + lg // 2), fill=shirt)
    d.ellipse((c - 8, c - 12, c + 8, c + 4), fill=hat)              # head
    d.ellipse((c - 3, c - 15, c + 3, c - 9), fill=hat)              # (its front)
    im = im.rotate(-ang, resample=Image.BICUBIC)
    return im.resize((14, 14), Image.LANCZOS)


for who, shirt, hat in (('HERO', (20, 20, 20, 255), (90, 90, 90, 255)),
                        ('PED', (230, 230, 230, 255), (120, 120, 120, 255))):
    for a in range(8):
        for st in range(2):
            to_frame('%s%d_%d' % (who, a, st), person(shirt, hat, st, a * 45))

# a tree's crown, from above (a park's)
im = Image.new('RGBA', (28, 28), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
d.ellipse((1, 1, 26, 26), fill=(60, 120, 60, 255))
for k in range(9):
    a = k * 40
    x, y = 14 + 7 * math.cos(math.radians(a)), 14 + 7 * math.sin(math.radians(a))
    d.ellipse((x - 4, y - 4, x + 4, y + 4), fill=(140, 190, 120, 255))
to_frame('TREE', im)

# -- out
print('/* gbc_art.h: made by mkgbcart.py from "Great Borrow Car 6" (the cars,')
print(' * CC0); the people and the trees drawn there. Each frame: its rows,')
print(' * ink (1 black) then mask (1 drawn), (w + 7) / 8 bytes a row each. */')
print()
print('#define GBC_NCARS\t%d' % len(CARS))
print('static const char *const gbc_car_name[GBC_NCARS] = {')
for _, nm in CARS:
    print('\t"%s",' % nm)
print('};')
print()
print('enum {')
for f in frames:
    print('\tF_%s,' % f[0])
print('\tGBC_NFRAMES')
print('};')
print()
data = bytearray()
out = []
for name, ox, oy, w, h, rows in frames:
    off = len(data)
    wb = (w + 7) // 8
    for plane in (0, 1):
        for r in rows:
            for i in range(wb):
                v = 0
                for b in range(8):
                    x = i * 8 + b
                    v = v << 1 | (1 if x < w and r[plane][x] else 0)
                data.append(v)
    out.append((name, ox, oy, w, h, off))
print('static const struct gbc_frame {')
print('\tsigned char ox, oy;\t/* (its corner, from the thing\'s middle) */')
print('\tunsigned char w, h;')
print('\tunsigned short off;')
print('} gbc_frame[GBC_NFRAMES] = {')
for name, ox, oy, w, h, off in out:
    print('\t{ %d, %d, %d, %d, %d },\t/* %s */' % (ox, oy, w, h, off, name))
print('};')
print()
print('/* sines of a turn in 256ths, times 1024 */')
print('static const short gbc_sin[256] = {')
for i in range(0, 256, 8):
    print('\t' + ', '.join('%d' % round(1024 * math.sin(2 * math.pi * k / 256)) for k in range(i, i + 8)) + ',')
print('};')
print()
print('static const unsigned char gbc_pix[%d] = {' % len(data))
for i in range(0, len(data), 16):
    print('\t' + ', '.join('0x%02x' % b for b in data[i:i + 16]) + ',')
print('};')
