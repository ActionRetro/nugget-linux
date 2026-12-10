#!/usr/bin/env python3
"""Super Action Guy's levels (actionguy.c's aglevels.h), built from pieces placed by
column and row (20 rows; the ground's top row 17 unless said), so no row's
spaces are counted by hand. A level is as wide as its last piece, rounded
up to 16 columns (the camera's step is half the screen: 16).

Characters (actionguy.c's):
  the ground: # grass, B stone, M the factory's metal, R the castle's
  stones, I steel, K brick, C the caves' cobbles, x crate; { } conveyors
  (carrying him left, right)
  = a platform you jump up through (its look the level's theme's), H ladder,
  ^ spikes, V spikes hanging (from above), s spring
  o coin, k key (all of them open the door), h heart (a life), D the door,
  P where he starts
  foes: w blob, b beetle (walk), f drone (flies to and fro), v bat (up and
  down)
  only to look at: " grass, , flowers, m mushroom, > sign, ! sign, c cloud,
  u bush, t tree, g tall grass, z dead tree, y sprout, l fence, q torch,
  r gravestone, j chain, i pillar, e (caves') mushroom, p plant, a rock,
  n vent

Each level has a theme (THEMES): its ground, its towers', its platforms'
look, and what's scattered to look at (decorate). The levels are put
together from pieces (s_...); every level, each key and the door, is
checked reachable from the start (check), or no aglevels.h.

  mkaglevels.py > aglevels.h"""

import random
import sys

ROWS = 20
LEVELS = []

# the themes: (their number in actionguy.c: the platforms' look), ground,
# towers, what grows on the ground, what's in the sky, what hangs
THEMES = {
    'meadow':  dict(n=0, ground='#', block='B', deco=',"m"gy,', sky='c', hang=''),
    'cave':    dict(n=1, ground='C', block='C', deco='epaepa"', sky='', hang='j'),
    'castle':  dict(n=2, ground='R', block='K', deco='qlrzq', sky='', hang='j'),
    'factory': dict(n=3, ground='M', block='I', deco='nnix', sky='', hang='j'),
    'sky':     dict(n=4, ground='#', block='I', deco=',"g"', sky='cc', hang=''),
}


class L:
    def __init__(self, name, w, theme):
        self.name = name
        self.w = w
        self.theme = theme
        self.t = THEMES[theme]
        self.g = [[' '] * w for _ in range(ROWS)]
        LEVELS.append(self)

    def put(self, x, y, c):
        self.g[y][x] = c
        return self

    def ground(self, x0, x1, top=17, c=None):
        for y in range(top, ROWS):
            for x in range(x0, x1 + 1):
                self.g[y][x] = c or self.t['ground']
        return self

    def block(self, x0, y0, x1, y1, c=None):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.g[y][x] = c or self.t['block']
        return self

    def plat(self, x0, x1, y, coins=True):
        for x in range(x0, x1 + 1):
            self.g[y][x] = '='
        if coins:
            self.coins(x0 + 1, x1 - 1, y - 1)
        return self

    def coins(self, x0, x1, y):
        for x in range(x0, x1 + 1, 2):
            self.g[y][x] = 'o'
        return self

    def ladder(self, x, y0, y1):
        for y in range(y0, y1 + 1):
            self.g[y][x] = 'H'
        return self

    def rows(self):
        return [''.join(r) for r in self.g]


SOLIDS = set('#BxMRIKC{}')


def decorate(lv, seed):
    """what's to look at, scattered: on the ground's top (where nothing
    is, and nothing above it either); in the sky; hanging from a ceiling"""
    rnd = random.Random(seed)
    g, t = lv.g, lv.t
    for x in range(lv.w):
        for y in range(1, ROWS - 1):
            if g[y][x] == ' ' and g[y + 1][x] in SOLIDS and g[y + 1][x] not in '{}x' and \
               g[y - 1][x] == ' ' and rnd.random() < 0.22:
                c = rnd.choice(t['deco'])
                if c == 'i':           # (a pillar: up from the ground, 2 or 3)
                    h = rnd.choice((2, 3))
                    if all(g[y - k][x] == ' ' for k in range(h + 1)):
                        for k in range(h):
                            g[y - k][x] = 'i'
                elif c == 'x':
                    pass               # (crates aren't scattered: they're solid)
                else:
                    g[y][x] = c
    if t['sky']:
        for x in range(2, lv.w - 2, 1):
            y = rnd.randrange(1, 7)
            if rnd.random() < 0.08 and all(g[yy][xx] == ' ' for yy in range(y - 1, y + 3)
                                            for xx in range(x - 2, x + 3)):
                g[y][x] = 'c'
    if t['hang']:
        for x in range(lv.w):
            if g[0][x] in SOLIDS and g[1][x] == ' ' and rnd.random() < 0.15:
                n = rnd.choice((1, 2, 2, 3))
                for k in range(1, n + 1):
                    if g[k][x] != ' ' or g[k + 1][x] != ' ':
                        break
                    g[k][x] = 'j'


def perches(lv, n, seed):
    """ledges up high over open ground -- above the view as he runs, out
    of a jump's reach, a flap or two more: coins on each, for whoever
    looks"""
    rnd = random.Random(seed * 7 + 3)
    g, placed, x = lv.g, 0, 8
    while x < lv.w - 10 and placed < n:
        y = rnd.choice((8, 9, 9, 10))       # (the ledge's row; ground's at 17)
        if all(g[17][xx] in SOLIDS and g[16][xx] in ' o' for xx in range(x - 1, x + 4)) and \
           all(g[yy][xx] in ' o' for yy in range(3, 16) for xx in range(x - 2, x + 5)):
            lv.block(x, y, x + 2, y, lv.t['ground'])
            lv.coins(x, x + 2, y - 1).put(x + 1, y - 1, 'o')
            placed += 1
            x += lv.w // (n + 1)
        else:
            x += 1


def ceiling(lv, x0, x1, rows=2, icicles=0.0, seed=0):
    """a ceiling, rows thick (the cave's, the castle's): spikes hanging
    from it here and there, over nothing he'd stand under to jump"""
    rnd = random.Random(seed)
    for y in range(rows):
        for x in range(x0, x1 + 1):
            lv.g[y][x] = lv.t['ground'] if lv.t['ground'] != '#' else 'B'
    for x in range(x0, x1 + 1):
        if rnd.random() < icicles and lv.g[rows][x] == ' ' and \
           all(lv.g[y][x] == ' ' for y in range(rows, 14)):
            lv.g[rows][x] = 'V'


# ---- pieces: each a stretch of the level (its own ground); returns its width ----

def s_flat(lv, x, w=8, foe=None):
    lv.ground(x, x + w - 1).coins(x + 2, x + w - 3, 16)
    if foe:
        lv.put(x + w // 2, 16, foe)
    return w


def s_gap(lv, x, gap=3, foe=None):
    lv.ground(x, x + 3).ground(x + 4 + gap, x + 7 + gap).coins(x + 4, x + 3 + gap, 14)
    if foe:
        lv.put(x + 6 + gap, 16, foe)
    return 8 + gap


def s_plats(lv, x, key=False, foe=None):
    lv.ground(x, x + 13).plat(x + 2, x + 6, 14).plat(x + 7, x + 11, 11)
    if key:
        lv.put(x + 9, 9, 'k')
    if foe:
        lv.put(x + 12, 16, foe)
    return 14


def s_tower(lv, x, h=6, key=False, foe=None):
    lv.ground(x, x + 11).block(x + 3, 17 - h, x + 8, 16).ladder(x + 2, 17 - h, 16)
    lv.coins(x + 4, x + 7, 16 - h)
    if key:
        lv.put(x + 8, 16 - h, 'k')
    if foe:
        lv.put(x + 10, 16, foe)
    return 12


def s_spikes(lv, x, w=6, foe=None):
    lv.ground(x, x + w + 5).block(x + 3, 16, x + 2 + w, 16, '^').plat(x + 3, x + 2 + w, 14)
    if foe:
        lv.put(x + 4 + w // 2, 10, foe)
    return w + 6


def s_bridge(lv, x, n=2, foe=None):
    lv.ground(x, x + 3)
    for i in range(n):
        lv.plat(x + 6 + 6 * i, x + 8 + 6 * i, 15 if i % 2 == 0 else 14)
    e = x + 6 + 6 * n
    lv.ground(e, e + 3)
    if foe:
        lv.put(x + 7 + 3 * n, 11, foe)
    return 6 + 6 * n + 4


def s_spring(lv, x, key=False, foe=None):
    lv.ground(x, x + 13).put(x + 3, 16, 's').plat(x + 1, x + 7, 10)
    if key:
        lv.put(x + 6, 9, 'k')
    if foe:
        lv.put(x + 11, 16, foe)
    return 14


def s_crates(lv, x, foe=None):
    lv.ground(x, x + 11)
    for i in range(3):
        lv.block(x + 3 + i, 16 - i, x + 3 + i, 16, 'x')
    lv.block(x + 6, 14, x + 7, 16, 'x').coins(x + 5, x + 7, 13)
    if foe:
        lv.put(x + 10, 16, foe)
    return 12


def s_cave(lv, x, w=12, foe=None):
    lv.ground(x, x + w - 1).block(x + 1, 10, x + w - 2, 12).coins(x + 2, x + w - 3, 16)
    if foe:
        lv.put(x + w // 2, 16, foe)
    return w


def s_shaft(lv, x, key=False, foe=None):
    lv.ground(x, x + 10).block(x + 4, 7, x + 6, 16).ladder(x + 3, 7, 16).coins(x + 4, x + 6, 6)
    if key:
        lv.put(x + 5, 5, 'k')
    if foe:
        lv.put(x + 9, 12, foe)
    return 11


def s_heart(lv, x):
    lv.ground(x, x + 5).plat(x + 1, x + 4, 14, coins=False).put(x + 2, 13, 'h')
    return 6


def s_steps(lv, x, n=4, key=False, foe=None):
    """up, a step a tile, a top across, and down again"""
    lv.ground(x, x + 2 * n + 5)
    for i in range(n):
        lv.block(x + 2 + i, 16 - i, x + 2 + i, 16)
        lv.block(x + 2 * n + 3 - i, 16 - i, x + 2 * n + 3 - i, 16)
    lv.block(x + n + 2, 17 - n, x + n + 3, 16).coins(x + n + 2, x + n + 3, 16 - n)
    if key:
        lv.put(x + n + 3, 15 - n, 'k')
    if foe:
        lv.put(x + n + 2, 12 - n, foe)
    return 2 * n + 6


def s_valley(lv, x, w=8, foe=None):
    """down two, along, up two"""
    lv.ground(x, x + 2).ground(x + 3, x + 3, top=18).ground(x + 4, x + 3 + w, top=19)
    lv.ground(x + 4 + w, x + 4 + w, top=18).ground(x + 5 + w, x + 7 + w)
    lv.coins(x + 5, x + 2 + w, 18)
    if foe:
        lv.put(x + 4 + w // 2, 18, foe)
    return w + 8


def s_columns(lv, x, n=4, foe=None, key=False):
    """columns over a pit, each higher, then lower: hop across"""
    lv.ground(x, x + 2)
    hs = [14, 12, 10, 12, 14, 13][:n]
    for i, top in enumerate(hs):
        cx = x + 5 + 4 * i
        lv.block(cx, top, cx + 1, ROWS - 1)
        lv.put(cx, top - 1, 'o')
        if key and i == n // 2:
            lv.put(cx + 1, top - 3, 'k')
    e = x + 5 + 4 * n + 1
    lv.ground(e, e + 2)
    if foe:
        lv.put(x + 5 + 4 * (n // 2) + 2, 8, foe)
    return e + 3 - x


def s_float(lv, x, n=3, foe=None, key=False):
    """islands in the air over a pit: 3 wide, up and down"""
    lv.ground(x, x + 2)
    ys = [15, 13, 14, 12, 15][:n]
    for i, y in enumerate(ys):
        ix = x + 5 + 6 * i
        lv.block(ix, y, ix + 2, y, lv.t['ground'] if lv.t['ground'] != 'C' else 'C')
        lv.coins(ix + 1, ix + 1, y - 1)
        if key and i == n - 1:
            lv.put(ix + 2, y - 2, 'k')
    e = x + 5 + 6 * n
    lv.ground(e, e + 2)
    if foe:
        lv.put(x + 3 + 3 * n, 9, foe)
    return e + 3 - x


def s_belt(lv, x, w=8, d='{', foe=None):
    """a conveyor over spikes, carrying him back (or on)"""
    lv.ground(x, x + w + 5).block(x + 3, 16, x + 2 + w, 16, '^')
    lv.block(x + 3, 14, x + 2 + w, 14, d).coins(x + 4, x + 1 + w, 13)
    if foe:
        lv.put(x + 3 + w // 2, 10, foe)
    return w + 6


def s_belts(lv, x, key=False, foe=None):
    """conveyors up a stair, each the other way"""
    lv.ground(x, x + 19)
    lv.block(x + 2, 16, x + 6, 16, '}').block(x + 8, 14, x + 12, 14, '{').block(x + 14, 12, x + 18, 12, '}')
    lv.coins(x + 9, x + 11, 13).coins(x + 15, x + 17, 11)
    if key:
        lv.put(x + 18, 10, 'k')
    if foe:
        lv.put(x + 10, 16, foe)
    return 20


def s_icicles(lv, x, w=10, foe=None):
    """a low roof, spikes hanging from it: no jumping -- slide by"""
    lv.ground(x, x + w + 3).block(x + 2, 9, x + w + 1, 12)
    for i in range(x + 3, x + w + 1, 2):
        lv.put(i, 13, 'V')
    lv.coins(x + 3, x + w, 16)
    if foe:
        lv.put(x + 2 + w // 2, 16, foe)
    return w + 4


def s_moat(lv, x, w=5, foe=None):
    """a castle's moat: spikes in a pit, a bridge over"""
    lv.ground(x, x + 2).ground(x + 3, x + 2 + w, top=19).block(x + 3, 18, x + 2 + w, 18, '^')
    lv.ground(x + 3 + w, x + 5 + w).plat(x + 2, x + 3 + w, 16, coins=False).coins(x + 3, x + 2 + w, 15)
    if foe:
        lv.put(x + 3 + w // 2, 15, foe)
    return w + 6


def s_wall(lv, x, h=4, key=False, foe=None):
    """a wall to climb (a ladder its near side), a drop the far"""
    lv.ground(x, x + 9).block(x + 3, 17 - h, x + 5, 16).ladder(x + 2, 17 - h, 16)
    lv.plat(x + 6, x + 8, 17 - h, coins=False).coins(x + 3, x + 5, 16 - h)
    if key:
        lv.put(x + 7, 16 - h, 'k')
    if foe:
        lv.put(x + 8, 16, foe)
    return 10


def build(name, w, theme, pieces, roof=None, seed=1):
    """the pieces in turn after a start; the room left spread between them
    (flat stretches), the door at the end; a roof (rows, icicles) over it
    all, and what's to look at"""
    used = 4 + 8 + sum(widths(pieces, theme))
    w = max(w, (used + 2 * len(pieces) + 15) // 16 * 16)   # (room: at least 2 between pieces)
    if w > 256:
        raise SystemExit('mkaglevels: %s: %d too long' % (name, w - 256))
    lv = L(name, w, theme)
    spare = w - used
    lv.ground(0, 3).put(1, 16, 'P')
    x, n = 4, len(pieces)
    for i, (f, kw) in enumerate(pieces):
        x += f(lv, x, **kw)
        pad = spare // n + (1 if i < spare % n else 0)
        if pad:
            lv.ground(x, x + pad - 1)
            if pad >= 5:
                lv.coins(x + 1, x + pad - 2, 16)
            x += pad
    lv.ground(x, w - 1).put(w - 3, 16, 'D').put(w - 6, 16, '>')
    perches(lv, 1 + w // 80, seed)
    if roof:
        ceiling(lv, 0, w - 1, rows=roof[0], icicles=roof[1], seed=seed)
    decorate(lv, seed)
    return lv


def widths(pieces, theme):         # (each piece's, drawn in a scratch level to measure)
    scratch = L.__new__(L)
    scratch.w = 1024
    scratch.t = THEMES[theme]
    scratch.g = [[' '] * 1024 for _ in range(ROWS)]
    return [f(scratch, 0, **kw) for f, kw in pieces]


def hand(name, w, theme, f, roof=None, seed=1):
    """a level drawn by hand (f), then a roof and what's to look at"""
    lv = L(name, w, theme)
    f(lv)
    perches(lv, 1, seed)
    if roof:
        ceiling(lv, 0, w - 1, rows=roof[0], icicles=roof[1], seed=seed)
    decorate(lv, seed)
    return lv


# ---- the levels ----

K = {'key': True}

# 1: running, jumping, a pit, a blob; one key
hand("Green Meadow", 48, 'meadow', lambda lv: (
    lv.ground(0, 15).ground(19, 47)
    .plat(9, 15, 14).plat(30, 35, 14).plat(13, 19, 11).plat(29, 34, 11)
    .plat(38, 42, 11, coins=False).plat(34, 39, 8)
    .put(40, 10, 'k').put(1, 16, 'P').put(45, 16, 'D').put(25, 16, 'w').put(23, 16, '>')), seed=11)

# 2: ladders, a spring, spikes; two keys
hand("Ladder Hill", 64, 'meadow', lambda lv: (
    lv.ground(0, 63)
    .block(13, 12, 22, 16, '#').ladder(12, 12, 16)
    .plat(14, 20, 9).plat(25, 29, 12, coins=False).put(27, 11, 'k')
    .put(33, 16, 's').plat(31, 37, 10)
    .put(39, 16, '^').put(40, 16, '^').coins(44, 48, 16)
    .ladder(57, 3, 16).plat(52, 56, 3, coins=False).put(54, 2, 'k')
    .put(1, 16, 'P').put(61, 16, 'D').put(27, 16, 'w').put(46, 16, 'b').put(51, 16, '>')), seed=12)

# 3: in the clouds: islands, pits all the way, drones
build("Sky Bridges", 80, 'sky', [
    (s_float, {'n': 3}), (s_bridge, {'n': 2, 'foe': 'f'}), (s_float, {'n': 4, 'key': True, 'foe': 'f'}),
    (s_flat, {'w': 6, 'foe': 'w'})], seed=13)

# 4: the caves: cobbles, a roof, mushrooms; conveyors' first
build("Mushroom Hollow", 112, 'cave', [
    (s_valley, {'foe': 'w'}), (s_cave, {'foe': 'b'}), (s_steps, {'n': 3, 'key': True}),
    (s_belt, {'w': 6, 'd': '}'}), (s_plats, {'key': True, 'foe': 'v'})], roof=(2, 0.25), seed=14)

# 5: a castle: towers, a moat, torches; two keys
build("Stone Keep", 128, 'castle', [
    (s_moat, {}), (s_tower, {'h': 6, 'key': True, 'foe': 'w'}), (s_wall, {'h': 4, 'foe': 'b'}),
    (s_moat, {'w': 6, 'foe': 'v'}), (s_steps, {'n': 4, 'key': True}), (s_heart, {})], seed=15)

# 6: the factory: conveyors, crates, metal
build("Conveyor Works", 144, 'factory', [
    (s_crates, {'foe': 'w'}), (s_belt, {'w': 7}), (s_belts, {'key': True}),
    (s_columns, {'n': 3}), (s_belt, {'w': 8, 'foe': 'f'}), (s_tower, {'h': 5, 'key': True, 'foe': 'b'})],
    roof=(1, 0.0), seed=16)

# 7: pits and bridges, out in the open
build("Pit Patrol", 160, 'meadow', [
    (s_bridge, {'n': 2}), (s_plats, {'key': True, 'foe': 'b'}), (s_valley, {'w': 6, 'foe': 'w'}),
    (s_spring, K), (s_crates, {'foe': 'w'}), (s_bridge, {'n': 2, 'foe': 'f'}),
    (s_columns, {'n': 4})], seed=17)

# 8: deeper: hanging spikes, bats, a low roof to slide under
build("Bat Caves", 176, 'cave', [
    (s_cave, {'foe': 'b'}), (s_shaft, K), (s_icicles, {'w': 10, 'foe': 'w'}), (s_gap, {}),
    (s_tower, {'h': 6, 'key': True, 'foe': 'v'}), (s_valley, {'w': 8, 'foe': 'b'}), (s_heart, {})],
    roof=(2, 0.3), seed=18)

# 9: springs over spikes
build("Spring Fields", 176, 'meadow', [
    (s_spring, K), (s_spikes, {'w': 5}), (s_spring, {'foe': 'w'}), (s_gap, {'gap': 4, 'foe': 'b'}),
    (s_spring, K), (s_spikes, {'w': 6, 'foe': 'f'}), (s_steps, {'n': 4, 'key': True}), (s_heart, {})],
    seed=19)

# 10: the castle's yard: graves, moats, walls
build("Grave Keep", 192, 'castle', [
    (s_moat, {'foe': 'v'}), (s_wall, {'h': 5, 'key': True, 'foe': 'b'}), (s_tower, {'h': 7, 'foe': 'v'}),
    (s_moat, {'w': 7}), (s_icicles, {'w': 8, 'foe': 'b'}), (s_steps, {'n': 4, 'key': True, 'foe': 'v'}),
    (s_moat, {'w': 6, 'foe': 'f'}), (s_wall, {'h': 6, 'key': True})], roof=(1, 0.15), seed=20)

# 11: high in the clouds: islands and columns
build("Cloud Hop", 208, 'sky', [
    (s_float, {'n': 4, 'foe': 'f'}), (s_columns, {'n': 5, 'key': True}), (s_bridge, {'n': 3, 'foe': 'f'}),
    (s_float, {'n': 5, 'key': True}), (s_spring, {'foe': 'w'}), (s_heart, {}),
    (s_float, {'n': 4, 'key': True, 'foe': 'f'})], seed=21)

# 12: the factory floor: belts each way, drones
build("Factory Floor", 224, 'factory', [
    (s_belts, {'key': True, 'foe': 'b'}), (s_belt, {'w': 8, 'foe': 'f'}), (s_crates, {'foe': 'w'}),
    (s_icicles, {'w': 10, 'foe': 'b'}), (s_columns, {'n': 4, 'key': True}), (s_belt, {'w': 9, 'd': '}', 'foe': 'f'}),
    (s_heart, {}), (s_belts, {'foe': 'w'}), (s_shaft, {'key': True, 'foe': 'f'})], roof=(1, 0.0), seed=22)

# 13: the deep caves: everything the caves have
build("Deep Caves", 240, 'cave', [
    (s_icicles, {'w': 12, 'foe': 'w'}), (s_shaft, {'key': True, 'foe': 'v'}), (s_valley, {'w': 10, 'foe': 'b'}),
    (s_float, {'n': 4, 'foe': 'v'}), (s_belt, {'w': 8}), (s_steps, {'n': 5, 'key': True, 'foe': 'v'}),
    (s_heart, {}), (s_icicles, {'w': 10, 'foe': 'b'}), (s_columns, {'n': 5, 'key': True, 'foe': 'v'})],
    roof=(2, 0.3), seed=23)

# 14: the high road: towers and bridges in the sky
build("High Road", 240, 'sky', [
    (s_tower, {'h': 6, 'foe': 'v'}), (s_bridge, {'n': 3, 'foe': 'f'}), (s_shaft, K),
    (s_spikes, {'w': 6, 'foe': 'v'}), (s_spring, {'key': True, 'foe': 'b'}), (s_float, {'n': 5, 'foe': 'f'}),
    (s_tower, {'h': 8, 'key': True, 'foe': 'v'}), (s_columns, {'n': 6, 'foe': 'f'}), (s_heart, {}),
    (s_spikes, {'w': 6, 'foe': 'f'}), (s_plats, {'key': True, 'foe': 'w'}), (s_gap, {'gap': 4})], seed=24)

# 15: the gauntlet: the factory's, and all of it
build("The Gauntlet", 256, 'factory', [
    (s_spikes, {'w': 6, 'foe': 'f'}), (s_belt, {'w': 9, 'foe': 'f'}), (s_tower, {'h': 7, 'key': True, 'foe': 'v'}),
    (s_icicles, {'w': 12, 'foe': 'b'}), (s_belts, {'key': True, 'foe': 'w'}),
    (s_columns, {'n': 6, 'key': True, 'foe': 'f'}), (s_heart, {}),
    (s_belt, {'w': 9, 'd': '}', 'foe': 'f'}), (s_float, {'n': 5, 'key': True, 'foe': 'f'}),
    (s_valley, {'w': 8, 'foe': 'b'}), (s_tower, {'h': 8, 'key': True, 'foe': 'v'})], roof=(1, 0.1), seed=25)


# ---- the check: every key and the door reachable from the start ----

def check(lv, up_to=3, across=None, judge=True):
    """(he, as a tile: stands where his tile's free and the one under it
    solid, a platform or a ladder, or on a ladder; walks, climbs, falls;
    jumps up to 3 tiles up and 4 across (5 rising 2 or less, 6 falling),
    standing tile to standing tile -- 3, 4, 5 tiles of gap, a little under
    what he can (JUMPV, GRAV, MAXV: some 63 pixels across rising 3, 72
    rising 2, 84 level) -- where the air's clear: from his column up to above
    the higher end, across at that height, and down to where he lands; a
    spring: 7 up. Spikes, and falling off the bottom, end him.)"""
    g, W = lv.g, lv.w

    def cell(x, y):
        if x < 0 or x >= W:
            return 'B'
        if y < 0:
            return ' '
        if y >= ROWS:
            return None
        return g[y][x]

    def free(x, y):
        c = cell(x, y)
        return c is not None and c not in SOLIDS and c != 'V'

    def stand(x, y):
        if not free(x, y) or cell(x, y) == '^' or y >= ROWS:
            return False
        if cell(x, y) == 'H':
            return True
        b = cell(x, y + 1)
        return b is not None and (b in SOLIDS or b in '=H')

    def land(x, y):
        while y < ROWS:
            if not free(x, y) or cell(x, y) == '^':
                return None
            if stand(x, y):
                return (x, y)
            y += 1
        return None

    start = [(x, y) for y in range(ROWS) for x in range(W) if g[y][x] == 'P'][0]
    seen, todo = {start}, [start]
    while todo:
        x, y = todo.pop()
        nxt = []
        for d in (-1, 1):
            if free(x + d, y) and cell(x + d, y) != '^':
                nxt.append(land(x + d, y))
        if cell(x, y) == 'H' or cell(x, y + 1) == 'H':
            if cell(x, y - 1) == 'H' or (cell(x, y) == 'H' and free(x, y - 1)):
                nxt.append((x, y - 1))
            if cell(x, y + 1) == 'H':
                nxt.append((x, y + 1))
        up = max(7, up_to) if cell(x, y) == 's' else up_to
        for ty in range(y - up, min(ROWS, y + 9)):
            dy = ty - y
            reach = across or (4 if dy <= -3 else 5 if dy <= 1 else 6)
            for tx in range(x - reach, x + reach + 1):
                if (tx, ty) == (x, y) or not stand(tx, ty):
                    continue
                peak = min(y, ty) - 1
                lo, hi = min(x, tx), max(x, tx)
                if all(free(x, r) for r in range(peak, y + 1)) and \
                   all(free(tx, r) for r in range(peak, ty + 1)) and \
                   all(free(cx, peak) for cx in range(lo, hi + 1)):
                    nxt.append((tx, ty))
        for p in nxt:
            if p and p not in seen:
                seen.add(p)
                todo.append(p)

    if not judge:
        return seen

    def got(kx, ky):               # (stood on, or reached by a jump from under it)
        return any((x, y) in seen for x in range(kx - 1, kx + 2) for y in range(ky, ky + 4)
                   if all(free(x, r) for r in range(ky, y + 1)))

    for y in range(ROWS):
        for x in range(W):
            c = g[y][x]
            if c == 'k' and not got(x, y):
                raise SystemExit('mkaglevels: %s: the key at %d, %d out of reach' % (lv.name, x, y))
            if c == 'D' and (x, y) not in seen:
                raise SystemExit('mkaglevels: %s: the door at %d, %d out of reach' % (lv.name, x, y))


def hide(lv, most=4):
    """coins hidden where only flying gets him -- up off the ground with
    his ears (3 flaps: 9 tiles up, more than a jump's 3, or 4 at its
    best): where he can stand, then, that no jump reaches; a few, apart,
    a coin or three each"""
    jump = check(lv, up_to=4, across=5, judge=False)
    fly = check(lv, up_to=9, across=6, judge=False)
    spots = sorted((x, y) for x, y in fly - jump
                   if 2 <= y <= 15 and lv.g[y][x] not in 'okhDHP=^V' and lv.g[y][x] not in SOLIDS)
    placed, last = 0, -99
    for x, y in spots:
        if placed == most or x - last < 20 or x < 6 or x > lv.w - 6:
            continue
        for xx in (x, x + 1, x + 2):
            if (xx, y) in spots:
                lv.g[y][xx] = 'o'
        last = x
        placed += 1
    return placed


def runs(r):
    """a row packed: its trailing spaces off; each run of 4 or more of a
    character ~, its length + 32 (to 94), the character -- the levels as
    they were, 256 wide, were 44 KB of the program (its 64 KB block of
    code to 128)"""
    r = r.rstrip(' ')
    out, i = [], 0
    while i < len(r):
        j = i
        while j < len(r) and r[j] == r[i] and j - i < 94:
            j += 1
        if j - i >= 4:
            out.append('~' + chr(32 + j - i) + r[i])
        else:
            out.append(r[i:j])
        i = j
    return ''.join(out)


def unruns(z, w):                  # (a check: as actionguy.c's start_level)
    out, i = [], 0
    while i < len(z):
        if z[i] == '~':
            out.append(z[i + 2] * (ord(z[i + 1]) - 32))
            i += 3
        else:
            out.append(z[i])
            i += 1
    return ''.join(out).ljust(w)


def main():
    print('/* aglevels.h: made by mkaglevels.py (its pieces, placed) */')
    print('#define NLEVEL\t%d' % len(LEVELS))
    print('static const struct blev {')
    print('\tconst char *name;')
    print('\tshort w;')
    print('\tchar theme;\t\t/* (its platforms\' look: 0 meadow, 1 cave, 2 castle, 3 factory, 4 sky) */')
    print('\tconst char *row[%d];\t/* (runs: ~, its length + 32, the character) */' % ROWS)
    print('} levels[NLEVEL] = {')
    for lv in LEVELS:
        rows = lv.rows()
        assert not any('~' in r for r in rows), lv.name
        assert sum(r.count('P') for r in rows) == 1, lv.name
        assert sum(r.count('D') for r in rows) >= 1, lv.name
        assert sum(r.count('k') for r in rows) >= 1, lv.name
        assert lv.w % 16 == 0 and lv.w >= 32 and lv.w <= 256, lv.name
        assert sum(r.count(c) for r in rows for c in 'wbfv') <= 48, lv.name
        check(lv)
        sys.stderr.write('%s: %d hidden\n' % (lv.name, hide(lv)))
        print('\t{ "%s", %d, %d, {' % (lv.name, lv.w, lv.t['n']))
        for r in rows:
            assert unruns(runs(r), lv.w) == r, lv.name
            print('\t\t"%s",' % runs(r).replace('\\', '\\\\').replace('"', '\\"'))
        print('\t} },')
    print('};')


if __name__ == '__main__':
    main()
