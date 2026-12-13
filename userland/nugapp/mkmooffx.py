#!/usr/bin/env python3
"""Legend of Moof's effects, drawn for it in the way of the vfx sheets
(moof/Vfx: square bits flying apart and shrinking away): each bit a square
of a shade (0 the lightest .. 3 black), a black line round them all, so
they show on any floor.

  BURST0..4   a pot or jar bursting: 24 x 24 round its tile -- a flash,
              then its shards (dark: they show on the light floor) and dust (white), out and down,
              smaller each time
  HITH0..3    a weapon's hit on what doesn't break (a wall, a rock, a
              chest): its spark at the tile's middle, the bits thrown
              back the way it came -- the thing on the right (flipped:
              the left)
  HITU0..3    the thing above (the bits down)
  HITD0..3    the thing below (the bits up)

mkmoofart.py takes them with the rest (effects()). Without the packs
mkmoofart.py reads, they can be put into the header there is:

  mkmooffx.py moof_art.h      (its frames read back, these put in place
                               of any there were, written again)"""
import re
import sys

BURST = [
    [(8, 7, 8, 0), (6, 9, 3, 0), (15, 8, 3, 0), (10, 5, 3, 0), (9, 14, 4, 0)],
    [(5, 5, 4, 2), (14, 4, 4, 2), (16, 12, 4, 0), (5, 13, 3, 0), (11, 16, 3, 2), (11, 9, 2, 0)],
    [(3, 4, 3, 2), (17, 2, 3, 2), (19, 13, 3, 0), (3, 15, 3, 0), (12, 19, 2, 2), (9, 8, 1, 0),
     (15, 9, 1, 0)],
    [(1, 6, 2, 2), (19, 4, 2, 2), (21, 16, 2, 0), (2, 19, 2, 0), (13, 21, 1, 2), (7, 10, 1, 0)],
    [(0, 10, 1, 2), (21, 8, 1, 2), (22, 20, 1, 0), (2, 22, 1, 0)],
]
# (a hit: 12 x 12, the thing at the frame's right edge, middle row; the
# bits back off it, to the left)
HIT = [
    [(9, 5, 3, 0), (10, 3, 1, 0), (10, 8, 1, 0), (7, 5, 1, 0)],
    [(6, 2, 2, 0), (5, 7, 2, 0), (8, 5, 2, 0)],
    [(3, 1, 2, 0), (2, 8, 1, 0), (5, 5, 1, 0)],
    [(1, 0, 1, 0), (0, 9, 1, 0)],
]


def bits(name, w, h, ox, oy, sq):
    """sq: (x, y, size, shade) squares -> a frame (name, ox, oy, w, h,
    rows of shade or None), outlined"""
    px = [[None] * w for _ in range(h)]
    for x, y, s, v in sq:
        for j in range(s):
            for i in range(s):
                if 0 <= x + i < w and 0 <= y + j < h:
                    px[y + j][x + i] = v
    for j in range(h):
        for i in range(w):
            if px[j][i] is None and any(0 <= j + b < h and 0 <= i + a < w and px[j + b][i + a] not in (None, 3)
                                        for a in (-1, 0, 1) for b in (-1, 0, 1)):	# (all round: square)
                px[j][i] = 3
    return (name, ox, oy, w, h, px)


def turned(sq, how):
    """a hit's squares turned: 'down' (the thing above), 'up' (below)"""
    if how == 'down':              # (the right edge to the top)
        return [(y, 11 - x - (s - 1), s, v) for x, y, s, v in sq]
    return [(y, x, s, v) for x, y, s, v in sq]   # (to the bottom)


def effects():
    out = [bits('BURST%d' % k, 24, 24, -4, -4, sq) for k, sq in enumerate(BURST)]
    # (each its spark at the tile's middle, 8, 8)
    out += [bits('HITH%d' % k, 12, 12, 8 - 11, 8 - 6, sq) for k, sq in enumerate(HIT)]
    out += [bits('HITU%d' % k, 12, 12, 8 - 6, 8, turned(sq, 'down')) for k, sq in enumerate(HIT)]
    out += [bits('HITD%d' % k, 12, 12, 8 - 6, 8 - 11, turned(sq, 'up')) for k, sq in enumerate(HIT)]
    return out


def read_header(path):
    """moof_art.h's frames, back: (name, ox, oy, w, h, rows)"""
    s = open(path).read()
    head = s[:s.index('enum {')]
    tab = re.findall(r'\{ (-?\d+), (-?\d+), (\d+), (\d+), (\d+) \},\t/\* (\w+) \*/', s)
    pix = bytes(int(v, 16) for v in re.findall(r'0x([0-9a-f]{2})', s[s.index('qa_pix['):]))
    frames = []
    for ox, oy, w, h, off, name in tab:
        ox, oy, w, h, off = int(ox), int(oy), int(w), int(h), int(off)
        bw, mw = (w + 3) // 4, (w + 7) // 8
        rows = []
        for y in range(h):
            r = []
            for x in range(w):
                v = pix[off + y * bw + x // 4] >> (6 - 2 * (x % 4)) & 3
                m = pix[off + h * bw + y * mw + x // 8] >> (7 - x % 8) & 1
                r.append(v if m else None)
            rows.append(r)
        frames.append((name, ox, oy, w, h, rows))
    return head, frames


def write_header(head, frames, out):
    """as mkmoofart.py writes it"""
    pix = bytearray()
    tab = []
    for name, ox, oy, w, h, px in frames:
        off = len(pix)
        bw = (w + 3) // 4
        for r in px:
            for i in range(bw):
                v = 0
                for k in range(4):
                    x = i * 4 + k
                    v = v << 2 | (r[x] if x < w and r[x] is not None else 0)
                pix.append(v)
        mw = (w + 7) // 8
        for r in px:
            for i in range(mw):
                v = 0
                for k in range(8):
                    x = i * 8 + k
                    v = v << 1 | (1 if x < w and r[x] is not None else 0)
                pix.append(v)
        tab.append((name, ox, oy, w, h, off))
    o = [head.rstrip('\n'), '', 'enum {']
    o += ['\tF_%s,' % t[0] for t in tab]
    o += ['\tQA_NFRAMES', '};', '', 'static const struct qa_frame {',
          '\tsigned char ox, oy;\t/* (from the tile it\'s drawn on) */', '\tunsigned char w, h;',
          '\tunsigned short off;\t/* (in qa_pix) */', '} qa_frame[QA_NFRAMES] = {']
    o += ['\t{ %d, %d, %d, %d, %d },\t/* %s */' % (ox, oy, w, h, off, name) for name, ox, oy, w, h, off in tab]
    o += ['};', '', 'static const unsigned char qa_pix[%d] = {' % len(pix)]
    o += ['\t' + ', '.join('0x%02x' % b for b in pix[i:i + 16]) + ',' for i in range(0, len(pix), 16)]
    o += ['};']
    open(out, 'w').write('\n'.join(o) + '\n')


if __name__ == '__main__':
    path = sys.argv[1] if len(sys.argv) > 1 else 'moof_art.h'
    head, frames = read_header(path)
    mine = effects()
    names = {f[0] for f in mine}
    frames = [f for f in frames if f[0] not in names] + mine
    write_header(head, frames, path)
