#!/usr/bin/env python3
"""The raycaster's walls (raycast.c's raytex.h), from raycaster-assets/
(opengameart, free to use: tileset.png's, oldschool_fps_wall_textures'): 64 by 64 tiles as gray levels, 0
(white) to TL (dark), a column at a time (as the walls are drawn), each
tile's contrast stretched -- dark stone, but its stones and their edges
told apart in the Plus's 1 bit (dithered on the screen, raycast.c).

  mkraytex.py > raytex.h     (ffmpeg reads the PNG)"""
import os, subprocess, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
A = os.path.join(ROOT, 'raycaster-assets')
OLD = os.path.join(A, 'oldschool_fps_wall_textures')
TL = 12                         # the darkest level (shading adds to it, raycast.c)
BLACK = 16                      # (black: the door's lines -- the dither's darkest)
CUT = 10                        # (the stretch: the lightest and darkest this % clipped -- mortar
                                # and stone told apart; sharpening only added noise)
# walls 1, 2, ...: (name, the PNG, its tile's corner)
TILES = [('stone bricks', os.path.join(A, 'tileset.png'), 64, 64),                # 1
         ('cobbles', os.path.join(A, 'tileset.png'), 0, 64),                     # 2
         ('stone blocks', os.path.join(OLD, 'Stone', 'Stone01.png'), 0, 0),      # 3
         ('gray bricks', os.path.join(OLD, 'Brick', 'Brick04.png'), 0, 0),       # 4
         ('planks', os.path.join(OLD, 'Wood', 'Wood01.png'), 0, 0),              # 5
         ('a portrait in stone', os.path.join(OLD, 'Stone', 'Stone04.png'), 0, 0),   # 6
         ('a jail cell', os.path.join(OLD, 'Tiles', 'Tiles01.png'), 0, 0),       # 7
         ('a metal door', os.path.join(OLD, 'Doors', 'Doors01.png'), 0, 0),      # 8: the time machine's
         ('a portrait in wood', os.path.join(OLD, 'Wood', 'Wood03.png'), 0, 0),  # 9
         ('a chalice', os.path.join(OLD, 'Wood', 'Wood02.png'), 0, 0),           # A
         ('a wooden door', 'door', 0, 0),                                         # D (11): drawn, door()
         ('the time machine\'s panel', 'panel', 0, 0),                           # T (12): panel()
         ('the time machine\'s panel, lit', 'panel_lit', 0, 0)]                  # (13: its button lit)
if len(sys.argv) > 1:           # (mkraytex.py FILE...: those, for a look)
    TILES = [(os.path.basename(f), f, 0, 0) for f in sys.argv[1:]]


def rgba(path):
    w, h = map(int, subprocess.check_output(
        ['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height',
         '-of', 'csv=p=0', path]).decode().strip().split(','))
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', path, '-f', 'rawvideo',
                                   '-pix_fmt', 'rgba', '-'])
    return w, h, raw


def tile(w, raw, x0, y0):
    lum = [[0] * 64 for _ in range(64)]
    for y in range(64):
        for x in range(64):
            i = ((y0 + y) * w + x0 + x) * 4
            r, g, b = raw[i], raw[i + 1], raw[i + 2]
            lum[y][x] = (299 * r + 587 * g + 114 * b) // 1000
    flat = sorted(v for row in lum for v in row)
    lo, hi = flat[len(flat) * CUT // 100], flat[len(flat) * (100 - CUT) // 100]
    if hi <= lo:
        hi = lo + 1
    out = [[0] * 64 for _ in range(64)]
    for y in range(64):
        for x in range(64):
            v = int((lum[y][x] - lo) * TL // (hi - lo))
            out[y][x] = TL - max(0, min(TL, v))      # (light: a low level, white)
    return out


def door():
    """an oak door, drawn here: boards, iron straps with rivets, a ring for a
    handle, in a stone jamb -- told from the walls at a glance: its wood
    light and nearly flat (the stone's mid grays and busy), its frame, the
    seams between its boards and its straps solid black (BLACK: past the
    walls' darkest), each two texels or more (a view column's 8 pixels
    wide, a one-texel line came and went)"""
    w, h, raw = rgba(os.path.join(OLD, 'Wood', 'Wood01.png'))
    t = [[1 + v // 5 for v in row] for row in tile(w, raw, 0, 0)]    # (levels 1 to 3: a grain)
    w, h, raw = rgba(os.path.join(OLD, 'Stone', 'Stone01.png'))
    st = tile(w, raw, 0, 0)
    for y in range(64):
        for x in range(64):
            if x < 5 or x > 58 or y < 4:            # the jamb and the lintel
                t[y][x] = st[y][x]
            elif x <= 8 or x >= 55 or y <= 7:       # (its frame: black, thick)
                t[y][x] = BLACK
            elif x in (20, 21, 31, 32, 42, 43):     # the boards' seams
                t[y][x] = BLACK
            elif 14 <= y <= 18 or 48 <= y <= 52:    # the straps
                rivet = y in (16, 50) and (x - 13) % 11 in (0, 1)
                t[y][x] = 0 if rivet else BLACK
    for y in range(64):                             # the ring, by the right edge
        for x in range(64):
            d = (x - 49) ** 2 + (y - 33) ** 2
            if 9 <= d <= 25:
                t[y][x] = BLACK
    return t


# a 3 by 5 font, for the panel's GO
GLYPH = {'G': ["###", "#..", "#.#", "#.#", "###"], 'O': ["###", "#.#", "#.#", "#.#", "###"]}


def panel(lit):
    """the time machine's panel, on its metal: a dark recess, a big round
    button (lit: white, ringed; else dark), GO under it (lit: white)"""
    w, h, raw = rgba(os.path.join(OLD, 'Doors', 'Doors01.png'))
    t = tile(w, raw, 0, 0)
    for y in range(64):
        for x in range(64):
            if 10 <= x <= 53 and 6 <= y <= 57:
                edge = x <= 11 or x >= 52 or y <= 7 or y >= 56
                t[y][x] = TL if edge else TL - 3        # (the recess)
            d = (x - 32) ** 2 + (y - 25) ** 2
            if d <= 13 ** 2:
                t[y][x] = TL if d >= 11 ** 2 else (0 if lit else TL // 2)
            if lit and 15 ** 2 <= d <= 16 ** 2 and 10 < x < 54 and 7 < y < 56:
                t[y][x] = 0                             # (a glow ring)
    for i, ch in enumerate('GO'):                       # (a dot 5 texels across, 3 down: the
        for r, row in enumerate(GLYPH[ch]):             # view's columns 8 pixels wide -- a G
            for c, on in enumerate(row):                # narrower lost its notch, far off)
                if on == '#':
                    for j in range(3):
                        for k in range(5):
                            t[40 + 3 * r + j][15 + 19 * i + 5 * c + k] = 0 if lit else TL - 5
    return t


def main():
    print('/* raytex.h: made by mkraytex.py from raycaster-assets/ -- don\'t edit */')
    print('#define TEX_N\t%d\n#define TEX_DARK\t%d' % (len(TILES), TL))
    print('static const unsigned char tex[TEX_N][64][64] = {\t/* [wall][column x][row y]: level * 4 */')
    for name, src, x0, y0 in TILES:
        if src == 'door':
            t = door()
        elif src.startswith('panel'):
            t = panel(src == 'panel_lit')
        else:
            w, h, raw = rgba(src)
            t = tile(w, raw, x0, y0)
        print('\t{\t/* %s */' % name)
        for x in range(64):     # (each level times 4: raycast.c's tables' step)
            print('\t\t{ ' + ','.join(str(4 * t[y][x]) for y in range(64)) + ' },')
        print('\t},')
    print('};')


if __name__ == '__main__':
    sys.exit(main())
