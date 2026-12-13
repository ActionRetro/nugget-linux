#!/usr/bin/env python3
"""Super Action Guy's art (actionguy.c's agart.h): the tiles it draws, 16 by
16, each 16 rows of 16 bits, the leftmost the top bit, 1 where the tile's
white (the game's background is black, as the art's) -- from

  Kenney's 1-Bit Platformer Pack (CC0, kenney.nl): its packed sheet, 400
  tiles, numbered across then down (the game's numbers for them: 0-399);
  only those the game uses kept (USED), the rest not built in;

  "monochrome caves" (public domain): a scene, cut into 16 by 16 cells,
  numbered across then down (0-255); the cells used (CAVE) the game's
  CAVE_T on, in their order -- C<cell> each.

What it keeps: tiles[] (only those), and tix[] -- each number's place in
it (255: none).

  mkagart.py > agart.h     (ffmpeg reads the PNGs)"""
import os
import subprocess

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
ASSETS = os.path.join(ROOT, 'platformer assets')
KENNEY = os.path.join(ASSETS, 'Tilemap', 'monochrome_tilemap_packed.png')
CAVES = os.path.join(ASSETS, 'monochrome-caves', 'bw.png')
CAVE_T = 433                       # (past the game's own, made in code: 400-428)


def ground_sets():                 # (the six ground sets: 4 by 4 each, edges and middles)
    out = []
    for base in (10, 15):
        for r0 in (5, 9, 13):
            out += [(r0 + r) * 20 + base + c for r in range(4) for c in range(4)]
    return out


USED = sorted(set(ground_sets() + [
    0, 2, 10, 16, 38, 40, 41, 53, 56, 58, 80, 96, 97, 122, 163, 164, 165, 185, 186,
    147, 148, 149,                 # platforms: meadow
    103, 104, 106,                 # cave
    160, 161, 162,                 # castle
    63, 64, 66,                    # sky
    123, 124, 125, 126,            # conveyors
    166,                           # spikes, hanging
    71, 51,                        # a block that falls, and about to
    74, 75,                        # signs: up there, down there
    13, 18, 35, 36, 223, 248, 12,          # cloud, tall grass, dead tree, sprout,
                                           # fence, torch, gravestone
] + list(range(260, 267)) + list(range(320, 325)) + list(range(360, 365)) + list(range(380, 385))))

CAVE = [
    129, 130, 131, 134, 135, 136, 137, 138, 142,   # cobbles: the top (its middles, several)
    145, 158, 168, 169, 216, 221,                  # its sides; specks within
    161, 162, 164, 165, 174,                       # its foot
    50,                                            # a girder (the factory's platforms)
    103, 243, 118, 120, 122, 76,                   # chain, pillar, mushroom, plant, rock, vent
]


# (drawn here: the flamethrowers and their flames -- # white. Each of the
# flames' a pair, flickering; the down ones these flipped top to bottom)
FIRE = {
    'body': [".....##..##.....", "....###.####....", "...####..####...", "...#####.#####..",
             "..###.##..####..", "..##..###..###..", "..###..###.###..", "...###.####.##..",
             "...####.#####...", "..####..##.###..", "..###..###..##..", "..##..####.###..",
             "...#.#####.##...", "...###.###.##...", "....####..###...", "....###..###...."],
    'tip':  ["........#.......", ".......##.......", ".......#........", "......##...#....",
             ".....###..##....", ".....##..##.....", "....###..##.....", "....##..###.#...",
             "...###.###..#...", "...##..##..##...", "..###.###.###...", "..##..###.##....",
             "..###.##..###...", "...###.###.##...", "...####.#####...", "....###..###...."],
    'spark': ["................", "................", "................", "................",
              "................", "................", "................", "................",
              "................", "................", "......#.........", ".....##...#.....",
              "....####.##.....", "....#######.....", "...#########....", "...####.####...."],
    'nozzle': ["....########....", "....#......#....", "....#.####.#....", "..###.#..#.###..",
               "..#...#..#...#..", "################", "#..............#", "#.############.#",
               "#.#..#....#..#.#", "#.#..#....#..#.#", "#.############.#", "#..............#",
               "#.##..####..##.#", "#..............#", "#..............#", "################"],
}


def fire_art():
    """FIRE_T on: the body (2), the tip (2), the spark -- up, then the same
    down -- and the nozzle, up and down (12)"""
    def rows(pic):
        return [sum(0x8000 >> x for x in range(16) if r[x] == '#') for r in pic]

    def mirror(v):
        return sum(0x8000 >> (15 - x) for x in range(16) if v & (0x8000 >> x))

    body, tip, spark = rows(FIRE['body']), rows(FIRE['tip']), rows(FIRE['spark'])
    body2 = [mirror(v) for v in body[4:] + body[:4]]       # (risen 4, and turned: a flicker)
    tip2 = [mirror(v) for v in tip]
    up = [body, body2, tip, tip2, spark]
    return up + [r[::-1] for r in up] + [rows(FIRE['nozzle']), rows(FIRE['nozzle'])[::-1]]


# (the block that falls, breaking: its tile (71) cracked -- a crack, then
# more -- the more cracked shaken a pixel over, then in four pieces (each
# its quarter, in place in its tile: drawn where the block was, then
# flown) and two bits of rubble. X are cracks: black where they cross)
CRACK1 = ["................", "........X.......", ".......X........", ".......X........",
          "........X.......", "........X.......", ".......X........", "......X.........",
          "......X.........", "................", "................", "................",
          "................", "................", "................", "................"]
CRACK2 = ["................", "........X.......", ".......X........", ".......X....X...",
          "........X..X....", "........XXX.....", ".......X........", "..XX..X.........",
          "....XXX.........", "......XX........", ".......X........", "........XX......",
          ".........X......", "........X.......", "........X.......", "................"]
RUBBLE = [["................", "................", "................", "................",
           "................", "................", "......##........", ".....####.......",
           "......###.......", "................", "................", "................",
           "................", "................", "................", "................"],
          ["................", "................", "................", "................",
           "................", "................", "................", ".......#........",
           "......###.......", ".......##.......", "................", "................",
           "................", "................", "................", "................"]]


def crumb_art(block):
    """CRUMB_T on: cracked, more, more shaken; its quarters (4); rubble (2)"""
    def rows(pic, ch='#'):
        return [sum(0x8000 >> x for x in range(16) if r[x] == ch) for r in pic]

    c1 = [b & ~k for b, k in zip(block, rows(CRACK1, 'X'))]
    c2 = [b & ~k for b, k in zip(block, rows(CRACK2, 'X'))]
    shaken = [(v >> 1) & 0xffff for v in c2]
    quarters = []
    for qy in (0, 1):
        for qx in (0, 1):
            m = 0xff00 if qx == 0 else 0x00ff
            quarters.append([v & m if (r >= 8) == bool(qy) else 0 for r, v in enumerate(c2)])
    return [c1, c2, shaken] + quarters + [rows(r) for r in RUBBLE]


def sheet(path, w):
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', path, '-f', 'rawvideo',
                                   '-pix_fmt', 'gray', '-'])
    assert len(raw) == w * w, (path, len(raw))
    return raw


def cell(raw, w, t):
    n = w // 16
    tx, ty = t % n * 16, t // n * 16
    rows = []
    for y in range(16):
        v = 0
        for x in range(16):
            if raw[(ty + y) * w + tx + x] >= 128:
                v |= 0x8000 >> x
        rows.append(v)
    return rows


def main():
    k, c = sheet(KENNEY, 320), sheet(CAVES, 256)
    fire = fire_art()
    crumb = crumb_art(cell(k, 320, 71))
    art = [cell(k, 320, t) for t in USED] + [cell(c, 256, t) for t in CAVE] + fire + crumb
    tix = [255] * (CAVE_T + len(CAVE) + len(fire) + len(crumb))
    for i, t in enumerate(USED):
        tix[t] = i
    for i in range(len(CAVE)):
        tix[CAVE_T + i] = len(USED) + i
    for i in range(len(fire) + len(crumb)):
        tix[CAVE_T + len(CAVE) + i] = len(USED) + len(CAVE) + i
    assert len(art) < 255
    print('/* agart.h: made by mkagart.py -- from Kenney\'s 1-Bit Platformer Pack')
    print(' * (CC0, kenney.nl) and "monochrome caves" (public domain): the tiles')
    print(' * the game draws, 16 rows of 16 bits each, 1 white */')
    print('#define CAVE_T\t%d' % CAVE_T)
    print('#define NCAVE\t%d' % len(CAVE))
    print('#define FIRE_T\t%d\t/* (the flames, up: body 2, tip 2, spark; down the same; the nozzle up, down) */'
          % (CAVE_T + len(CAVE)))
    print('#define NFIRE\t%d' % len(fire))
    print('#define CRUMB_T\t%d\t/* (the block that falls: cracked, more, shaken; its quarters 4; rubble 2) */'
          % (CAVE_T + len(CAVE) + len(fire)))
    print('#define NCRUMBT\t%d' % len(crumb))
    for i, t in enumerate(CAVE):
        print('#define C%d\t%d' % (t, CAVE_T + i))
    print('static const unsigned short tiles[%d][16] = {' % len(art))
    for a in art:
        print('\t{ %s },' % ', '.join('0x%04x' % v for v in a))
    print('};')
    print('static const unsigned char tix[%d] = {\t/* (each number\'s tile in tiles[]; 255 none) */' % len(tix))
    for i in range(0, len(tix), 20):
        print('\t' + ', '.join(str(v) for v in tix[i:i + 20]) + ',')
    print('};')


if __name__ == '__main__':
    main()
