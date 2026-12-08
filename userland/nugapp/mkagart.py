#!/usr/bin/env python3
"""Super Action Guy's art (actionguy.c's agart.h): Kenney's 1-Bit Platformer Pack (CC0,
kenney.nl), its 400 tiles of 16 by 16 from the packed sheet, each 16 rows
of 16 bits, the leftmost the top bit, 1 where the tile's white (the game's
background is black, as the pack's).

  mkagart.py > agart.h     (ffmpeg reads the PNG)"""
import os, subprocess

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
SHEET = os.path.join(ROOT, 'platformer assets', 'Tilemap', 'monochrome_tilemap_packed.png')
N = 20          # tiles across (and down)

raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', SHEET, '-f', 'rawvideo',
                               '-pix_fmt', 'gray', '-'])
W = N * 16
assert len(raw) == W * W, len(raw)

print('/* agart.h: made by mkagart.py from Kenney\'s 1-Bit Platformer Pack')
print(' * (CC0, kenney.nl): its tiles, 16 rows of 16 bits each, 1 white */')
print('static const unsigned short tiles[%d][16] = {' % (N * N))
for t in range(N * N):
    tx, ty = t % N * 16, t // N * 16
    rows = []
    for y in range(16):
        v = 0
        for x in range(16):
            if raw[(ty + y) * W + tx + x] >= 128:
                v |= 0x8000 >> x
        rows.append('0x%04x' % v)
    print('\t{ %s },' % ', '.join(rows))
print('};')
