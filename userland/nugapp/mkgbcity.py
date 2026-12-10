#!/usr/bin/env python3
"""Great Borrow Car 6's art (gbcity.c's gbcity_art.h): all of it from a
city tileset, bought, never in the repository -- so this reads it where it
is (GBC/City, not in the tree) and the header goes to the build's own
folder, never kept (make-floppy.sh: floppy/build/gbcity_art.h). Without
the tileset there, no Great Borrow Car 6.

The tileset is a Game Boy Color city: white on black, 8 by 8 tiles. Kept
as it is drawn -- the screen black where it's black (the game's 1 bits
black, as the Plus's).

  The vehicles: each kind's four views (up, right, down, left -- the order
  of its heading), the sheet's own, or its side view turned over for the
  other way. A frame's ink (1 black) and mask (1 drawn): its shape filled,
  and a pixel's black line round it, so it shows on a white line.

  The people: each of them, and a step (turned over).

  The buildings, a lot each: a group of them as laid out on a sheet (its
  pieces within 12 pixels of each other: a courtyard's four corners one
  lot), in 8 by 8 cells -- each a cell of the table (its bits, the same
  ones once), and solid if the building's in most of it (not its ground:
  the black joined to the lot's edge). As many lots as the budget takes,
  the sheets in turn; the table and the lots' cells packed (mkraypack.py's
  packing), unpacked at the start.

  mkgbcity.py TILESET_DIR > gbcity_art.h"""
import glob
import math
import os
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mkraypack import pack, unpack     # noqa: E402

DIR = sys.argv[1] if len(sys.argv) > 1 else 'GBC/City'
IN_CELLS = 40                      # (a block's inside, in cells: gbcity.c's IN * 2)
BUDGET = 60000                     # (the lots, unpacked: the table's 8 a cell, 2 a cell placed)

# the vehicles: (name, up, right, down, left), each the sheet's box (x, y, w, h)
# and, a "-" before it, turned over
V = {0: (113, 18, 14, 11), 1: (129, 18, 14, 11), 2: (162, 17, 12, 13), 4: (194, 17, 12, 13),
     6: (225, 17, 14, 12), 8: (113, 48, 29, 15), 9: (155, 48, 26, 15), 10: (193, 48, 30, 15),
     11: (241, 48, 37, 15), 12: (281, 66, 12, 26), 13: (297, 65, 12, 28), 14: (162, 73, 12, 20),
     15: (178, 73, 12, 20), 16: (113, 80, 21, 14), 17: (138, 80, 21, 14), 18: (216, 80, 29, 14),
     19: (249, 80, 29, 14)}
KINDS = [
    ('Little Hatchback', 4, 1, 2, 0),
    ('Coupe', 4, 6, 2, -6),
    ('Delivery Van', 14, 17, 15, 16),
    ('Box Truck', 12, 19, 13, 18),
    ('Flatbed', 12, 8, 13, -8),
    ('Tanker (full)', 12, 9, 13, -9),
    ('Freight Truck', 12, 10, 13, -10),
    ('Long Hauler', 12, 11, 13, -11),
]

frames = []        # (name, w, h, ink rows, mask rows): 1 black, 1 drawn


def sheet(name):
    return Image.open(os.path.join(DIR, name)).convert('L')


def white_of(im, box, flip=False):
    x0, y0, w, h = box
    px = im.load()
    rows = [[px[x0 + x, y0 + y] > 128 for x in range(w)] for y in range(h)]
    return [r[::-1] for r in rows] if flip else rows


def outside(white):
    """the black joined to the picture's edge (4 ways)"""
    h, w = len(white), len(white[0])
    out = [[False] * w for _ in range(h)]
    st = [(x, y) for x in range(w) for y in (0, h - 1)] + [(x, y) for y in range(h) for x in (0, w - 1)]
    st = [(x, y) for x, y in st if not white[y][x]]
    for x, y in st:
        out[y][x] = True
    while st:
        x, y = st.pop()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < w and 0 <= ny < h and not out[ny][nx] and not white[ny][nx]:
                out[ny][nx] = True
                st.append((nx, ny))
    return out


def add_frame(name, white):
    """white: rows of the thing's white (the rest of its box black): its
    shape filled, and a pixel's line round it"""
    h, w = len(white), len(white[0])
    W, H = w + 2, h + 2
    wh = [[False] * W for _ in range(H)]
    for y in range(h):
        for x in range(w):
            wh[y + 1][x + 1] = white[y][x]
    out = outside(wh)
    shape = [[not out[y][x] for x in range(W)] for y in range(H)]
    mask = [[shape[y][x] or any(0 <= y + dy < H and 0 <= x + dx < W and shape[y + dy][x + dx]
                                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
             for x in range(W)] for y in range(H)]
    ink = [[mask[y][x] and not wh[y][x] for x in range(W)] for y in range(H)]
    frames.append((name, W, H, ink, mask))


def lots(im, R=12):
    w, h = im.size
    px = im.load()
    white = [[px[x, y] > 128 for x in range(w)] for y in range(h)]
    seen = [[False] * w for _ in range(h)]
    out = []
    for y in range(h):
        for x in range(w):
            if white[y][x] and not seen[y][x]:
                st, n = [(x, y)], 0
                seen[y][x] = True
                x0 = x1 = x
                y0 = y1 = y
                while st:
                    cx, cy = st.pop()
                    n += 1
                    x0, x1, y0, y1 = min(x0, cx), max(x1, cx), min(y0, cy), max(y1, cy)
                    for dy in range(-R, R + 1):
                        ny = cy + dy
                        if not 0 <= ny < h:
                            continue
                        for dx in range(-R, R + 1):
                            nx = cx + dx
                            if 0 <= nx < w and white[ny][nx] and not seen[ny][nx]:
                                seen[ny][nx] = True
                                st.append((nx, ny))
                if n > 300:
                    out.append((x0, y0, x1 - x0 + 1, y1 - y0 + 1))
    return out


def main():
    cv = sheet('CharAndVechicles.png')
    for name, *views in KINDS:
        for d, v in enumerate(views):
            add_frame('V%d_%d' % (KINDS.index((name, *views)), d), white_of(cv, V[abs(v)], v < 0))
    # the people: the sheet's 16 by 16 places, 5 across, 5 down (the
    # last row's first a dog); each one's box, tight
    npeople = 0
    for j in range(5):
        for i in range(5):
            x0, y0 = 16 + 16 * i, 16 + 16 * j
            wh = white_of(cv, (x0, y0, 16, 16))
            ys = [y for y in range(16) if any(wh[y])]
            xs = [x for x in range(16) if any(wh[y][x] for y in range(16))]
            if not ys:
                continue
            box = (x0 + xs[0], y0 + ys[0], xs[-1] - xs[0] + 1, ys[-1] - ys[0] + 1)
            add_frame('P%d_0' % npeople, white_of(cv, box))
            add_frame('P%d_1' % npeople, white_of(cv, box, True))
            npeople += 1

    # the buildings
    cells = {bytes([0xff] * 8): 0}             # (cell 0: black, the ground)
    table = [bytes([0xff] * 8)]
    by_sheet = []
    for f in sorted(glob.glob(os.path.join(DIR, 'buildings_tiles*.png'))):
        im = Image.open(f).convert('L')
        ls = [b for b in lots(im) if b[2] <= IN_CELLS * 8 and b[3] <= IN_CELLS * 8 and
              b[2] >= 32 and b[3] >= 32]
        ls.sort(key=lambda b: -b[2] * b[3])
        by_sheet.append((im, ls))
    chosen, used = [], 0
    while any(ls for _, ls in by_sheet):
        for im, ls in by_sheet:
            if not ls:
                continue
            box = ls.pop(0)
            x0, y0, w, h = box
            cw, ch = (w + 7) // 8, (h + 7) // 8
            wh = white_of(im, (x0, y0, min(cw * 8, im.width - x0), min(ch * 8, im.height - y0)))
            wh = [r + [False] * (cw * 8 - len(r)) for r in wh]
            wh += [[False] * (cw * 8)] * (ch * 8 - len(wh))
            ground = outside(wh)
            idx, new = [], {}
            for cy in range(ch):
                for cx in range(cw):
                    b = bytes(sum(0x80 >> i for i in range(8) if not wh[cy * 8 + j][cx * 8 + i])
                              for j in range(8))
                    solid = sum(not ground[cy * 8 + j][cx * 8 + i] for j in range(8) for i in range(8)) >= 24
                    if b not in cells and b not in new:
                        new[b] = len(table) + len(new)
                    idx.append((cells.get(b, new.get(b)), solid))
            cost = 8 * len(new) + 2 * len(idx)
            if used + cost > BUDGET:
                continue
            for b, k in new.items():
                cells[b] = k
            table += sorted(new, key=lambda b: new[b])
            used += cost
            chosen.append((cw, ch, idx))
    assert len(table) < 0x8000

    data = b''.join(table)
    ztab = pack(data)
    assert unpack(ztab, len(data)) == data
    lot_idx = b''.join(bytes(((k >> 8) | (0x80 if s else 0), k & 0xff)) for _, _, idx in chosen for k, s in idx)
    zidx = pack(lot_idx)
    assert unpack(zidx, len(lot_idx)) == lot_idx

    p = print
    p('/* gbcity_art.h: made by mkgbcity.py from the city tileset -- not kept,')
    p(' * not passed on: the art is bought, not ours to share. Each frame: its')
    p(' * rows, ink (1 black) then mask (1 drawn), (w + 7) / 8 bytes a row each. */')
    p('#define GBC_NKINDS\t%d' % len(KINDS))
    p('static const char *const gbc_kind_name[GBC_NKINDS] = {')
    for k in KINDS:
        p('\t"%s",' % k[0])
    p('};')
    p('#define GBC_NPEOPLE\t%d\t/* (the last: a dog) */' % npeople)
    p('enum { F_V0 = 0, F_P0 = %d, GBC_NFRAMES = %d };\t/* (a vehicle: F_V0 + kind * 4 + heading; '
      'a person: F_P0 + who * 2 + step) */' % (4 * len(KINDS), len(frames)))
    p('static const struct gbc_frame {')
    p('\tsigned char ox, oy;\t/* (its corner, from the thing\'s middle) */')
    p('\tunsigned char w, h;')
    p('\tunsigned short off;')
    p('} gbc_frame[GBC_NFRAMES] = {')
    pix = bytearray()
    for name, w, h, ink, mask in frames:
        wb = (w + 7) // 8
        off = len(pix)
        for rows in (ink, mask):
            for r in rows:
                for k in range(wb):
                    pix.append(sum(0x80 >> i for i in range(8) if k * 8 + i < w and r[k * 8 + i]))
        p('\t{ %d, %d, %d, %d, %d },\t/* %s */' % (-(w // 2), -(h // 2), w, h, off, name))
    p('};')
    p('static const unsigned char gbc_pix[%d] = {' % len(pix))
    for i in range(0, len(pix), 16):
        p('\t' + ', '.join('0x%02x' % b for b in pix[i:i + 16]) + ',')
    p('};')
    p('/* sines of a turn in 256ths, times 1024 */')
    p('static const short gbc_sin[256] = {')
    for i in range(0, 256, 8):
        p('\t' + ', '.join('%d' % round(1024 * math.sin(2 * math.pi * k / 256)) for k in range(i, i + 8)) + ',')
    p('};')
    p('/* the buildings: the cells\' table (8 rows each, 1 black; cell 0 the')
    p(' * ground) and the lots, each its cells across then down -- 2 bytes a')
    p(' * cell, its number in the table, the top bit solid -- packed */')
    p('#define CELL_N\t%d' % len(table))
    p('#define LOT_N\t%d' % len(chosen))
    p('#define LOTIDX_LEN\t%d' % len(lot_idx))
    p('static const struct lot { unsigned char w, h; unsigned short at; } lot[LOT_N] = {')
    at = 0
    for cw, ch, idx in chosen:
        p('\t{ %d, %d, %d },' % (cw, ch, at))
        at += len(idx)
    p('};')
    for nm, z in (('cell_z', ztab), ('lotidx_z', zidx)):
        p('static const unsigned char %s[%d] = {' % (nm, len(z)))
        for k in range(0, len(z), 24):
            p('\t' + ','.join(str(b) for b in z[k:k + 24]) + ',')
        p('};')
    sys.stderr.write('mkgbcity: %d frames (%d bytes), %d lots, %d cells (%d bytes packed of %d)\n' %
                     (len(frames), len(pix), len(chosen), len(table), len(ztab) + len(zidx), used))


if __name__ == '__main__':
    main()
