#!/usr/bin/env python3
"""Time Guy 3D's sprites (raycast.c's raysprites.h), from raycaster-assets/
(opengameart, free to use; the officer, Nmn's): the frog's frames, the
officer's, and the pickups, 32 by 32
gray levels a column at a time (0 white to 16 black; 255 not there), drawn
scaled in the view (each level times 4, as the shade tables' step), each
column's first and last rows; and the gun, already dithered to the view's pixels
(bits and a mask), as it's shown: the hand cannon; and the HUD's face.

  mkraysprites.py > raysprites.h     (ffmpeg reads the PNGs)"""
import os, subprocess, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
A = os.path.join(ROOT, 'raycaster-assets')
CLEAR = 255
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def rgba(path):
    w, h = map(int, subprocess.check_output(
        ['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height',
         '-of', 'csv=p=0', path]).decode().strip().split(','))
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', path, '-f', 'rawvideo',
                                   '-pix_fmt', 'rgba', '-'])
    return w, h, raw


def frame(w, raw, x0, y0, size=64, key=True):
    """a frame's pixels: luminance, or None where there's nothing (clear,
    or the sheet's background colour, its corner's)"""
    def px(x, y):
        i = (y * w + x) * 4
        return raw[i], raw[i + 1], raw[i + 2], raw[i + 3]
    bg = px(x0, y0)
    out = [[None] * size for _ in range(size)]
    for y in range(size):
        for x in range(size):
            r, g, b, a = px(x0 + x, y0 + y)
            if a < 128 or (key and (r, g, b) == bg[:3]):
                continue
            out[y][x] = (299 * r + 587 * g + 114 * b) // 1000
    return out


def levels(frames, darkest=15, curve=1.0):
    """luminance to levels, the contrast stretched over all the frames
    together (one look for the frog, its frames alike); curve over 1 lifts
    the darks (the officer's dark blue, else all black)"""
    vals = sorted(v for f in frames for row in f for v in row if v is not None)
    lo, hi = vals[len(vals) * 2 // 100], vals[len(vals) * 98 // 100]
    hi = max(hi, lo + 1)

    def lv(v):
        k = 1 - max(0.0, min(1.0, (v - lo) / (hi - lo)))
        return int(darkest * k ** curve + 0.5) if curve != 1.0 else \
            darkest - max(0, min(darkest, (v - lo) * darkest // (hi - lo)))
    return [[[None if v is None else lv(v) for v in row] for row in f] for f in frames]


def half(f):
    """64 to 32: each 2 by 2, there if most of it is"""
    out = [[None] * 32 for _ in range(32)]
    for y in range(32):
        for x in range(32):
            vs = [f[2 * y + j][2 * x + i] for j in (0, 1) for i in (0, 1)]
            vs = [v for v in vs if v is not None]
            if len(vs) >= 2:
                out[y][x] = sum(vs) // len(vs)
    return out


# the officer's sheet: its frames' boxes (x0, x1) on each row (y0, y1) --
# each row a pose seen from 8 ways, the first from the front (ours)
OFF_ROWS = [(22, 85), (97, 165), (177, 241), (251, 318), (327, 390), (396, 460), (474, 540),
            (553, 621), (653, 709)]
OFF_X = [(41, 75), (42, 76), (43, 76), (43, 77), (43, 80), (49, 78), (50, 79), (44, 82)]
OFF_DIE = [(30, 80), (96, 148), (231, 282), (364, 423), (432, 489)]	# (5 of its 7)
OFF_SCALE = 28 / 68             # (68 pixels tall: 28 of the 32 rows, a man shorter than a wall)


def off_frame(w, raw, x0, x1, y0, y1):
    """a frame of the officer's, scaled into 32 by 32: centered, its feet on
    the bottom row; each pixel there if most of what it covers is"""
    def px(x, y):
        i = (y * w + x) * 4
        return raw[i], raw[i + 1], raw[i + 2]
    bg = px(0, 0)
    out = [[None] * 32 for _ in range(32)]
    k = 1 / OFF_SCALE
    cx = (x0 + x1) / 2
    for y in range(32):
        for x in range(32):
            sx0, sy0 = cx + (x - 16) * k, y1 - (32 - y) * k
            vs, n = [], 0
            for j in range(int(sy0), int(sy0 + k)):
                for i in range(int(sx0), int(sx0 + k)):
                    if j < y0 or j >= y1 or i < x0 or i >= x1:
                        n += 1
                        continue
                    c = px(i, j)
                    n += 1
                    if c != bg:
                        vs.append((299 * c[0] + 587 * c[1] + 114 * c[2]) // 1000)
            if n and len(vs) * 2 >= n:
                out[y][x] = sum(vs) // len(vs)
    return out


def outline(f, lv=15, white=False):
    """its edge black (each pixel there with a side not): told from a
    textured wall behind it, in 1 bit; white, a ring of white round that
    too (a foe: told from a dark wall as well)"""
    n4 = ((-1, 0), (1, 0), (0, -1), (0, 1))
    out = [[None if f[y][x] is None else
            lv if any(not (0 <= y + j < 32 and 0 <= x + i < 32) or f[y + j][x + i] is None
                      for j, i in n4) else f[y][x]
            for x in range(32)] for y in range(32)]
    if white:
        for y in range(32):
            for x in range(32):
                if f[y][x] is None and any(0 <= y + j < 32 and 0 <= x + i < 32 and
                                           f[y + j][x + i] is not None for j, i in n4):
                    out[y][x] = 0
    return out


def pickup(fn, tall, curve=1.0):
    """a pickup's picture (pickups/: free to use), its box fitted to tall
    rows of 32, centered, on the floor (the bottom row)"""
    w, h, raw = rgba(os.path.join(A, 'pickups', fn))
    on = [[raw[(y * w + x) * 4 + 3] >= 128 for x in range(w)] for y in range(h)]
    ys = [y for y in range(h) if any(on[y])]
    xs = [x for x in range(w) if any(on[y][x] for y in range(h))]
    x0, x1, y0, y1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    sc = min(tall / (y1 - y0), 30 / (x1 - x0))
    out = [[None] * 32 for _ in range(32)]
    ox, oy = (32 - (x1 - x0) * sc) / 2, 32 - (y1 - y0) * sc
    for y in range(32):
        for x in range(32):
            sx, sy = int(x0 + (x - ox) / sc), int(y0 + (y - oy) / sc)
            if x0 <= sx < x1 and y0 <= sy < y1 and on[sy][sx]:
                j = (sy * w + sx) * 4
                out[y][x] = (299 * raw[j] + 587 * raw[j + 1] + 114 * raw[j + 2]) // 1000
    return outline(levels([out], 15, curve)[0])


def fit(f, tall):
    """a 64 square frame's picture, its box fitted to tall rows of 32,
    centered, on the floor; outlined"""
    ys = [y for y in range(64) if any(v is not None for v in f[y])]
    xs = [x for x in range(64) if any(f[y][x] is not None for y in range(64))]
    x0, x1, y0, y1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    sc = min(tall / (y1 - y0), 30 / (x1 - x0))
    ox, oy = (32 - (x1 - x0) * sc) / 2, 32 - (y1 - y0) * sc
    out = [[None] * 32 for _ in range(32)]
    for y in range(32):
        for x in range(32):
            sx, sy = int(x0 + (x - ox) / sc), int(y0 + (y - oy) / sc)
            if x0 <= sx < x1 and y0 <= sy < y1:
                out[y][x] = f[sy][sx]
    return outline(out)


def art(rows):
    """a 16 by 16 drawing ('#' black, '+' gray, '.' white, ' ' nothing), doubled"""
    m = {'#': 16, '+': 8, '.': 0, ' ': None}
    out = [[None] * 32 for _ in range(32)]
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            for j in (0, 1):
                for i in (0, 1):
                    out[2 * y + j][2 * x + i] = m[c]
    return out


HEALTH = [
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
    "    ########    ",
    "    #......#    ",
    "    #..##..#    ",
    "    #.####.#    ",
    "    #.####.#    ",
    "    #..##..#    ",
    "    #......#    ",
    "    ########    ",
    "                "]
SHELLS = [
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
    "   ##     ##    ",
    "  #++#   #++#   ",
    "  #++#   #++#   ",
    "  #++#   #++#   ",
    "  ####   ####   ",
    " ############## ",
    " #............# ",
    " #.##########.# ",
    " ############## ",
    "                "]
AMMO = [
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
    "    #  #  #     ",
    "   ### ### ###  ",
    "   #+# #+# #+#  ",
    "   #+# #+# #+#  ",
    "  ############  ",
    "  #..........#  ",
    "  #.########.#  ",
    "  #..........#  ",
    "  ############  ",
    "                "]


def gun(w, raw, x0, y0, wpx, rows, name, bn='_bits', mn='_mask'):
    """a gun frame dithered to the view's pixels: wpx across, rows down
    (the bottom of the 64 by 64 frame), bits and mask, a row's bytes -- from
    its first row with anything in it (its row there: the result)"""
    f = frame(w, raw, x0, y0, key=False)
    f = levels([f], 15)[0]
    sx, sy = 64 / wpx, 64 / rows
    bits, mask = [], []
    for y in range(rows):
        for xb in range(wpx // 8):
            b = m = 0
            for i in range(8):
                x = xb * 8 + i
                v = f[int(y * sy + sy / 2)][int(x * sx + sx / 2)]
                if v is None:
                    continue
                m |= 0x80 >> i
                if BAYER[y & 3][x & 3] < v + 1:
                    b |= 0x80 >> i
            bits.append(b)
            mask.append(m)
    rb = wpx // 8
    top = next((y for y in range(rows) if any(mask[y * rb:(y + 1) * rb])), rows - 1)
    bits, mask = bits[top * rb:], mask[top * rb:]
    al = ' __attribute__((aligned(4)))' if bn == 'b' else ''	# (2x: read as longs)
    print('static const unsigned char %s%s[%d]%s = { %s };' % (name, bn, len(bits), al, ','.join(map(str, bits))))
    print('static const unsigned char %s%s[%d]%s = { %s };' % (name, mn, len(mask), al, ','.join(map(str, mask))))
    return top


# the HUD's face (toughguyfaces.png: opengameart, free, no credit asked):
# [row, column] of its 32 by 32 cells -- rows 0-6 the hurt he is, each
# looking left, ahead, right; the rest one each
FACES = [(r, c) for r in range(7) for c in range(3)] + [
    (7, 1),     # FACE_WORST: nearly done for
    (0, 3),     # FACE_OUCH: hit
    (7, 0),     # FACE_GRIN: something picked up
    (3, 3),     # FACE_GLARE: a foe down
    (7, 2)]     # FACE_DEAD


def face(w, raw, r, c, lo, hi):
    """a face at twice its size, 64 square, dithered: its rows' bytes"""
    out = []
    for y in range(64):
        for xb in range(8):
            b = 0
            for i in range(8):
                x = xb * 8 + i
                j = ((r * 32 + y // 2) * w + c * 32 + x // 2) * 4
                if raw[j + 3] < 128:
                    continue                    # (clear: white)
                rr, gg, bb = raw[j], raw[j + 1], raw[j + 2]
                v = (299 * rr + 587 * gg + 114 * bb) // 1000
                k = 1 - max(0.0, min(1.0, (v - lo) / (hi - lo)))
                lv = int(16 * k ** 0.9 + 0.5)
                if rr > gg + 80 and rr > bb + 80:
                    lv = 16                     # (blood: black -- as gray, it was the skin's)
                if BAYER[y & 3][x & 3] < lv:
                    b |= 0x80 >> i
            out.append(b)
    return out


def dead_eyes(f):
    """the dead face (the sheet's gray: in 1 bit, as any other) -- its eyes
    X'd out, on white"""
    px = [[f[y * 8 + x // 8] >> (7 - x % 8) & 1 for x in range(64)] for y in range(64)]
    for x0 in (18, 36):
        for y in range(18, 29):
            for x in range(x0 - 1, x0 + 11):
                px[y][x] = 0
        for i in range(10):                         # (two dots thick)
            for j in (0, 1):
                px[19 + i][x0 + i + j] = 1
                px[19 + i][x0 + 9 - i - j] = 1
    return [sum(px[y][xb * 8 + i] << (7 - i) for i in range(8)) for y in range(64) for xb in range(8)]


def icons(w, raw):
    """the HUD's weapon pictures: each still frame, its picture's box fitted
    to 40 by 32, dithered: rows of 5 bytes"""
    print('static const unsigned char weap_icon[4][32 * 5] = {')
    for r in range(4):
        f = levels([frame(w, raw, 64, 64 * r, key=False)])[0]
        ys = [y for y in range(64) if any(v is not None for v in f[y])]
        xs = [x for x in range(64) if any(f[y][x] is not None for y in range(64))]
        x0, x1, y0, y1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
        sc = min(40 / (x1 - x0), 32 / (y1 - y0), 3)
        ox, oy = (40 - (x1 - x0) * sc) / 2, 32 - (y1 - y0) * sc
        out = []
        for y in range(32):
            for xb in range(5):
                b = 0
                for i in range(8):
                    x = xb * 8 + i
                    sx, sy = int(x0 + (x - ox) / sc), int(y0 + (y - oy) / sc)
                    if x0 <= sx < x1 and y0 <= sy < y1 and f[sy][sx] is not None and \
                            BAYER[y & 3][x & 3] < f[sy][sx] + 1:
                        b |= 0x80 >> i
                out.append(b)
        print('\t{ ' + ','.join(map(str, out)) + ' },')
    print('};')


def faces():
    w, h, raw = rgba(os.path.join(A, 'toughguyfaces.png'))
    vals = sorted((299 * raw[j] + 587 * raw[j + 1] + 114 * raw[j + 2]) // 1000
                  for r, c in FACES for y in range(32) for x in range(32)
                  for j in [((r * 32 + y) * w + c * 32 + x) * 4] if raw[j + 3] >= 128)
    lo, hi = vals[len(vals) * 2 // 100], vals[len(vals) * 98 // 100]
    print('#define FACE_WORST\t21\n#define FACE_OUCH\t22\n#define FACE_GRIN\t23')
    print('#define FACE_GLARE\t24\n#define FACE_DEAD\t25\n#define FACE_N\t\t26')
    print('static const unsigned char face_bits[FACE_N][64 * 8] = {\t/* 64 square: rows of 8 bytes */')
    for r, c in FACES:
        f = face(w, raw, r, c, lo, hi)
        if (r, c) == FACES[-1]:
            f = dead_eyes(f)
        print('\t{ ' + ','.join(map(str, f)) + ' },')
    print('};')


# the foes from Doom-like sheets (opengameart, free, no credit asked):
# each row a pose seen from several ways, the first from the front (ours);
# the last row (or two) its death. (name, file, row gap, x to skip from,
# walk rows, aim, fire, pain, death rows, height in rows of 32)
SHEETS = [
    ('ratman', 'ratman_paletted.png', 3, 0, (0, 1, 2, 3), 4, 5, 6, (-1,), 27),
    ('bmonkey', 'bmonkey_paletted.png', 3, 0, (0, 1, 2, 3), 4, 5, 7, (-1,), 26),
    ('bug', 'bug_fullsheet_palette.png', 3, 0, (0, 1, 2, 3), 7, 8, 10, (-1,), 20),
    ('outcast', 'outcast_paletted.png', 3, 0, (0, 1, 2, 3), 4, 5, 10, (-1,), 28),
    ('hindring', 'hindring_paletted.png', 3, 0, (0, 1, 2, 3), 4, 5, 7, (-1,), 25),
    ('droid', 'droid_sheet.png', 3, 90, (0, 1, 2, 3), 5, 6, 7, (-2, -1), 22),
    ('wargrin', 'wargrinsheet_a_palleted.png', 0, 0, (0, 1, 2, 3), 4, 5, 7, (-1,), 25),
    ('harubus', 'harubus_sheet_palleted(1).png', 3, 0, (0, 1, 2, 3), 6, 7, 9, (-2, -1), 31),
    ('outleader', 'outleader_paletted.png', 3, 0, (0, 1, 2, 3), 4, 5, 10, (-1,), 30)]
KF = 12         # (a foe's frames: walk 4, aim, fire, pain, dying 5)


def sheet_boxes(w, raw, gap, skipx):
    """a sheet's frames: for each row (its top, bottom), its frames' (x0, x1)"""
    def bg(x, y):
        i = (y * w + x) * 4
        r, g, b, a = raw[i], raw[i + 1], raw[i + 2], raw[i + 3]
        return a < 128 or (r, g, b) == corner or (r < 40 and g > 200 and b > 200)
    corner = tuple(raw[0:3])
    h = len(raw) // 4 // w
    mask = [[not bg(x, y) for x in range(w)] for y in range(h)]

    def runs(a, g):
        out, s, last = [], None, None
        for i, v in enumerate(a):
            if v:
                if s is None:
                    s = i
                last = i
            elif s is not None and i - last > g:
                out.append((s, last + 1))
                s = None
        if s is not None:
            out.append((s, last + 1))
        return out
    rows = runs([any(m[skipx:]) for m in mask], gap)
    out = []
    for y0, y1 in rows:
        cols = [any(mask[y][x] for y in range(y0, y1)) for x in range(w)]
        out.append(((y0, y1), [b for b in runs(cols, 3) if b[0] >= skipx and b[1] - b[0] > 4]))
    return out, mask


def sheet_frame(w, raw, mask, box, sc, lift=0):
    """a frame (x0, x1, y0, y1), scaled by sc into 32 square: centered, its
    feet on the bottom row; a pixel there if most of what it covers is"""
    x0, x1, y0, y1 = box
    k = 1 / sc
    out = [[None] * 32 for _ in range(32)]
    # (its feet: the lowest row there in it)
    yb = max(y for y in range(y0, y1) if any(mask[y][x0:x1])) + 1
    cx = (x0 + x1) / 2
    for y in range(32):
        for x in range(32):
            sx0, sy0 = cx + (x - 16) * k, yb - (32 - lift - y) * k
            vs, n = [], 0
            for j in range(int(sy0), int(sy0 + k + 0.999)):
                for i in range(int(sx0), int(sx0 + k + 0.999)):
                    n += 1
                    if y0 <= j < y1 and x0 <= i < x1 and mask[j][i]:
                        q = (j * w + i) * 4
                        vs.append((299 * raw[q] + 587 * raw[q + 1] + 114 * raw[q + 2]) // 1000)
            if n and len(vs) * 2 >= n:
                out[y][x] = sum(vs) // len(vs)
    return out


def sheet_foe(spec):
    name, fn, gap, skipx, walk, aim, fire, pain, death, tall = spec
    w, h, raw = rgba(os.path.join(A, fn))
    rows, mask = sheet_boxes(w, raw, gap, skipx)

    def front(r):
        (y0, y1), b = rows[r]
        return (b[0][0], b[0][1], y0, y1)
    poses = [front(r) for r in walk] + [front(r) for r in (aim, fire, pain)]
    dying = [(a, b, y0, y1) for r in death for (y0, y1), bs in [rows[r]] for a, b in bs]
    dying = [dying[i * (len(dying) - 1) // 4] for i in range(5)]   # (5 of them, evenly)
    hw = [(b[1] - b[0], b[3] - b[2]) for b in poses]
    sc = min(tall / hw[0][1], 31 / max(x for x, y in hw))
    fr = [sheet_frame(w, raw, mask, b, sc) for b in poses + dying]
    return [outline(f, white=True) for f in levels(fr, 15, 1.5)]


def main():
    print('/* raysprites.h: made by mkraysprites.py from raycaster-assets/ -- don\'t edit */')
    w, h, raw = rgba(os.path.join(A, 'frogmon_stand.png'))
    frog = [frame(w, raw, 0, 0)]
    w, h, raw = rgba(os.path.join(A, 'frogmon_walk.png'))
    frog += [frame(w, raw, 64 * i, 0) for i in range(4)]
    w, h, raw = rgba(os.path.join(A, 'frogmon_die.png'))
    frog += [frame(w, raw, 64 * i, 0) for i in range(5)]
    frog = [outline(half(f), white=True) for f in levels(frog)]
    # (the frog: walking, its standing for aim, bite and hurt; dying)
    frog = frog[1:5] + [frog[0]] * 3 + frog[5:10]
    # the officer: walking, aiming, firing, hit, dying (from the front)
    w, h, raw = rgba(os.path.join(A, 'officer-sheet.png'))
    off = [off_frame(w, raw, OFF_X[r][0], OFF_X[r][1], *OFF_ROWS[r]) for r in range(1, 8)]
    off += [off_frame(w, raw, a, b, *OFF_ROWS[8]) for a, b in OFF_DIE]
    off = [outline(f, white=True) for f in levels(off, 15, 1.8)]
    # the foes in their order (raycast.c's foe[]): frog, ratman, officer, ...
    names = ['frog', 'ratman', 'officer'] + [sp[0] for sp in SHEETS[1:]]
    foes = {'frog': frog, 'officer': off}
    for sp in SHEETS:
        foes[sp[0]] = sheet_foe(sp)
    # the pickups: health, bullets, shells; the machine gun and the cannon
    # (the weapons sheet's still frames, rows 2 and 3, fitted small)
    w, h, raw = rgba(os.path.join(A, 'fps_weapons.png'))
    wp = [fit(f, 13) for f in levels([frame(w, raw, 64, 128, key=False), frame(w, raw, 64, 192, key=False)])]
    spr = [f for n in names for f in foes[n]] + [
        art(HEALTH), pickup('ammo-pistol 32px.png', 12, 2.2),
        pickup('ammo-shotgun 32px.png', 13)] + wp
    n = len(names)
    print('#define NKIND\t%d\t/* (foes\' kinds: %s) */' % (n, ', '.join(names)))
    print('#define KF\t%d\t/* (a kind\'s frames: walk 4, aim, fire, pain, dying 5) */' % KF)
    print('#define SPR_HEALTH\t%d\n#define SPR_AMMO\t%d\n#define SPR_SHELLS\t%d' % (n * KF, n * KF + 1, n * KF + 2))
    print('#define SPR_MGUN\t%d\n#define SPR_CANNON\t%d\n#define SPR_N\t\t%d' % (n * KF + 3, n * KF + 4, len(spr)))
    print('#define SPR_CLEAR\t%d' % CLEAR)
    # (each column only its rows there -- a CLEAR before and after, as the
    # drawing may look one past -- at an even place in spr_data; columns
    # alike stored once)
    data, seen, offs = [], {}, []
    for f in spr:
        row = []
        for x in range(32):
            ys = [y for y in range(32) if f[y][x] is not None]
            if not ys:
                row.append(0)
                continue
            col = tuple([CLEAR] + [CLEAR if f[y][x] is None else 4 * min(15, f[y][x])
                                   for y in range(ys[0], ys[-1] + 1)] + [CLEAR])
            if col not in seen:
                if len(data) & 1:
                    data.append(CLEAR)
                seen[col] = len(data) // 2
                data.extend(col)
            row.append(seen[col])
        offs.append(row)
    assert len(data) < 131072
    print('static const unsigned char spr_data[%d] = {\t/* columns: CLEAR, their rows, CLEAR */' % len(data))
    for i in range(0, len(data), 32):
        print('\t' + ','.join(map(str, data[i:i + 32])) + ',')
    print('};')
    print('static const unsigned short spr_off[SPR_N][32] = {\t/* (each column\'s, in 2s) */')
    for row in offs:
        print('\t{ ' + ','.join(map(str, row)) + ' },')
    print('};')
    print('static const unsigned char spr_y0[SPR_N][32] = {')
    for f in spr:
        ys = [[y for y in range(32) if f[y][x] is not None] for x in range(32)]
        print('\t{ ' + ','.join(str(c[0] if c else 32) for c in ys) + ' },')
    print('};')
    print('static const unsigned char spr_y1[SPR_N][32] = {')
    for f in spr:
        ys = [[y for y in range(32) if f[y][x] is not None] for x in range(32)]
        print('\t{ ' + ','.join(str(c[-1] + 1 if c else 0) for c in ys) + ' },')
    print('};')
    sys.stderr.write('sprites: %d frames, %d bytes of columns\n' % (len(spr), len(data)))
    # the gun: the hand cannon, still and firing (the sheet's last row)
    w, h, raw = rgba(os.path.join(A, 'fps_weapons.png'))
    print('#define GUN_W\t64\t/* (the view\'s pixels) */\n#define GUN_H\t32')
    # (the screen's own pixels: 128 square)
    # (each weapon -- the sheet's rows: knife, pistol, machine gun, cannon --
    # still and firing; the knife's stab its fourth frame)
    tops = []
    for r, nm in enumerate(('knife', 'pistol', 'mgun', 'cannon')):
        tops.append((gun(w, raw, 64, 64 * r, 128, 128, 'gun_%s_0' % nm, 'b', 'm'),
                     gun(w, raw, 192 if r == 0 else 128, 64 * r, 128, 128, 'gun_%s_1' % nm, 'b', 'm')))
    print('static const unsigned char *const gun_bm[4][2][2] = {\t/* [weapon][firing][bits, mask] */')
    for nm in ('knife', 'pistol', 'mgun', 'cannon'):
        print('\t{ { gun_%s_0b, gun_%s_0m }, { gun_%s_1b, gun_%s_1m } },' % (nm, nm, nm, nm))
    print('};')
    print('static const unsigned char gun_top[4][2] = {\t/* (each\'s first row stored, of 128) */')
    print('\t' + ', '.join('{ %d, %d }' % t for t in tops) + ' };')
    icons(w, raw)
    faces()


if __name__ == '__main__':
    sys.exit(main())
