#!/usr/bin/env python3
"""Super Action Guy's levels (actionguy.c's aglevels.h): twenty, made for
running, jumping and flying (his ears: 3 flaps a time off the ground), put
together from pieces left to right, the ground's height carried from one
to the next (its top row gy; rows to 19 below it). A level is as wide as
its pieces, rounded up to 16 columns (the camera's step: half the screen).

Characters (actionguy.c's):
  the ground: # grass, B stone, M the factory's metal, R the castle's
  stones, I steel, K brick, C the caves' cobbles, x crate; { } conveyors
  (carrying him left, right); X a block that falls, 2 s after he's on it
  (back 5 s later)
  = a platform you jump up through (its look the level's theme's), H ladder,
  ^ spikes, V spikes hanging (from above)
  o coin, k key (all of them open the door), h heart (a life), D the door,
  P where he starts
  foes: w blob, b beetle (walk; stomp them), f drone (to and fro, 4 tiles
  either way; not to be stomped), F drone (8 either way), v bat (up and
  down 1.5 tiles), U bat (4 up and down, slower)
  flamethrowers: J in a floor, burning up; L in a ceiling, burning down
  (to what's solid, 5 tiles at most; two facing, half the way each, in
  turn): on 1.2 s of every 3.2, a spark first; along a row, a beat apart
  signs: A something up there, Q something down there (off the screen),
  > the way on, ! look out
  only to look at: " grass, , flowers, m mushroom, c cloud, g tall grass,
  z dead tree, y sprout, l fence, q torch, r gravestone, j chain,
  i pillar, e (caves') mushroom, p plant, a rock, n vent

Each level is checked (check, with agsim.py: his moves as the game steps
them, flaps and all, at walking speed): the door and every key reachable
from the start, or no aglevels.h. Coins go where only flying gets him too
(hide).

  mkaglevels.py > aglevels.h"""

import random
import sys

import agsim

ROWS = 20
LEVELS = []
SOLIDS = agsim.SOLIDS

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
        assert 1 <= y < ROWS and 0 <= x < self.w, (self.name, 'put', x, y, c)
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

    def coins(self, x0, x1, y, step=2):
        if y < 1:
            return self
        for x in range(x0, x1 + 1, step):
            if self.g[y][x] == ' ':
                self.g[y][x] = 'o'
        return self

    def ladder(self, x, y0, y1):
        for y in range(y0, y1 + 1):
            self.g[y][x] = 'H'
        return self

    def rows(self):
        return [''.join(r) for r in self.g]


# ---- a level, built: pieces left to right, the ground's height carried ----

class B:
    def __init__(self, name, theme, gy=17, roof=None, seed=1):
        self.lv = L(name, 256, theme)
        self.t = self.lv.t
        self.gy, self.roof, self.seed = gy, roof, seed
        self.lv.ground(0, 5, gy).put(1, gy - 1, 'P')
        self.x = 6

    # (the ground at gy from x0 to x1)
    def gr(self, x0, x1, top=None):
        self.lv.ground(x0, x1, self.gy if top is None else top)

    def flat(self, w=8, foes='', coins=True):
        """level ground; walkers on it, fliers over it"""
        x, gy, lv = self.x, self.gy, self.lv
        self.gr(x, x + w - 1)
        if coins and w >= 6:
            lv.coins(x + 2, x + w - 3, gy - 1, 3)
        for i, f in enumerate(foes):
            fx = x + (i + 1) * w // (len(foes) + 1)
            lv.put(fx, gy - 1 if f in 'wb' else gy - 4, f)
        self.x += w
        return self

    def gap(self, w=4, foe='', key=False, item=None):
        """a pit, w wide (5 or more: flying), ground 3 wide beyond; a flier
        in it (f, F a drone across it, U a bat rising out of it), a key or
        a heart over its middle"""
        x, gy, lv = self.x, self.gy, self.lv
        lv.coins(x + 1, x + w - 2, gy - (3 if w <= 4 else 5))
        for i, f in enumerate(foe):
            fx = x + (i + 1) * w // (len(foe) + 1)
            lv.put(fx, gy if f == 'U' else gy - (3 if w <= 6 else 5), f)
        if key or item:
            lv.put(x + w // 2, gy - 6, 'k' if key else item)
        self.x += w
        self.gr(self.x, self.x + 2)
        self.x += 3
        return self

    def crumbles(self, w=6, foe='', key=False):
        """a pit with blocks that fall across it: keep going"""
        x, gy, lv = self.x, self.gy, self.lv
        lv.block(x, gy, x + w - 1, gy, 'X')
        lv.coins(x + 1, x + w - 2, gy - 1)
        for i, f in enumerate(foe):
            lv.put(x + (i + 1) * w // (len(foe) + 1), gy - 4, f)
        if key:
            lv.put(x + w // 2, gy - 3, 'k')
        self.x += w
        self.gr(self.x, self.x + 2)
        self.x += 3
        return self

    def stairs(self, n=3, rise=2, foe='', key=False):
        """blocks that fall, up a stair over a pit, to higher ground"""
        x, gy, lv = self.x, self.gy, self.lv
        n = max(1, min(n, (gy - 10) // rise))  # (the ground kept to row 10 or lower)
        for i in range(n):
            lv.block(x + 1 + 3 * i, gy - rise * (i + 1), x + 2 + 3 * i, gy - rise * (i + 1), 'X')
            lv.put(x + 1 + 3 * i, gy - rise * (i + 1) - 1, 'o')
        if foe:
            lv.put(x + 3 * n // 2, gy - rise * n - 3, foe)
        self.gy = gy - rise * n
        if key:
            lv.put(x + 3 * n + 2, self.gy - 3, 'k')
        self.x = x + 3 * n + 1
        self.gr(self.x, self.x + 3)
        self.x += 4
        return self

    def wall(self, h=5, w=3, item=None, foe=''):
        """a wall to get over (a jump to 3; past that, flying), coins on it"""
        x, gy, lv = self.x, self.gy, self.lv
        h = min(h, gy - 5)
        self.gr(x, x + w + 4)
        lv.block(x + 2, gy - h, x + 1 + w, gy - 1)
        lv.coins(x + 2, x + 1 + w, gy - h - 1, 1)
        if item:
            lv.put(x + 2 + w // 2, gy - h - 1, item)
        for f in foe:
            lv.put(x + 2 + w // 2, max(1, gy - h - 4), f)
        self.x += w + 5
        return self

    def cliff(self, h=4, ledge=False, foe='', item=None):
        """the ground up h (past 3, flying; a ledge half way, if asked)"""
        x, gy, lv = self.x, self.gy, self.lv
        h = max(1, min(h, gy - 10))
        self.gr(x, x + 2)
        if ledge:
            lv.plat(x, x + 2, gy - h // 2 - 1, coins=False)
        for i, f in enumerate(foe):
            lv.put(x + 1, gy - 2 - 3 * i, f)
        self.gy = gy - h
        self.x = x + 3
        self.gr(self.x, self.x + 3)
        if item:
            lv.put(self.x + 2, self.gy - 1, item)
        self.x += 4
        return self

    def drop(self, h=3):
        """the ground down h"""
        x = self.x
        self.gr(x, x + 2)
        self.gy += h
        self.gr(x + 3, x + 5)
        self.x += 6
        return self

    def ladder(self, h=6, item=None):
        """a tower with a ladder up its side, coins on top"""
        x, gy, lv = self.x, self.gy, self.lv
        self.gr(x, x + 10)
        lv.block(x + 3, gy - h, x + 7, gy - 1).ladder(x + 2, gy - h, gy - 1)
        lv.coins(x + 4, x + 7, gy - h - 1, 1)
        if item:
            lv.put(x + 7, gy - h - 1, item)
        self.x += 11
        return self

    def high(self, h=8, item=None, foe=''):
        """a ledge h up over the ground -- out of sight from it, an up sign
        under it -- coins on it, and maybe more"""
        x, gy, lv = self.x, self.gy, self.lv
        h = min(h, gy - 3)                      # (the room there is above)
        self.gr(x, x + 9)
        ly = gy - h
        lv.block(x + 4, ly, x + 6, ly, self.t['block'] if self.t['ground'] == '#' else self.t['ground'])
        lv.coins(x + 4, x + 6, ly - 1, 1)
        if item:
            lv.put(x + 5, ly - 1, item)
        lv.put(x + 2, gy - 1, 'A')
        for f in foe:
            lv.put(x + 8, gy - 4, f)
        self.x += 10
        return self

    def low(self, item=None, foe=''):
        """a room under the ground, down a hole -- a down sign by it --
        coins in it, and maybe more; back up the hole, flying"""
        x, gy, lv = self.x, self.gy, self.lv
        assert gy <= 14, (lv.name, 'low: the ground too low for a room under it')
        self.gr(x, x + 12)
        for y in range(gy, ROWS - 1):          # (the hole and the room: cleared)
            for xx in range(x + 3, x + 5):
                lv.g[y][xx] = ' '
        for y in range(gy + 2, ROWS - 1):
            for xx in range(x + 3, x + 12):
                lv.g[y][xx] = ' '
        lv.coins(x + 6, x + 11, ROWS - 2, 1)
        if item:
            lv.put(x + 10, ROWS - 2, item)
        for f in foe:
            lv.put(x + 8, ROWS - 2 if f in 'wb' else ROWS - 4, f)
        lv.put(x + 1, gy - 1, 'Q')
        self.x += 13
        return self

    def islands(self, n=3, w=6, dys=(0, -2, 1, -1, 2), foe='', key=False):
        """islands 3 wide over a pit, w apart, up and down"""
        x, gy, lv = self.x, self.gy, self.lv
        ix = x
        for i in range(n):
            ix = x + w + (w + 3) * i
            y = gy + dys[i % len(dys)]
            lv.block(ix, y, ix + 2, y, self.t['block'] if self.t['ground'] == '#' else self.t['ground'])
            lv.put(ix + 1, y - 1, 'o')
            if i < len(foe):
                f = foe[i]
                lv.put(ix - w // 2, gy if f == 'U' else gy - 4, f)
            if key and i == n - 1:
                lv.put(ix + 1, y - 4, 'k')
        self.x = ix + 3 + w
        self.gr(self.x, self.x + 2)
        self.x += 3
        return self

    def spikes(self, w=8, foe=''):
        """spikes on the ground, platforms over them"""
        x, gy, lv = self.x, self.gy, self.lv
        self.gr(x, x + w + 3)
        lv.block(x + 2, gy - 1, x + w + 1, gy - 1, '^')
        for px in range(x + 2, x + w + 1, 4):
            lv.plat(px, px + 1, gy - 3, coins=False).put(px, gy - 4, 'o')
        for i, f in enumerate(foe):
            lv.put(x + 4 + 4 * i, gy - 6, f)
        self.x += w + 4
        return self

    def belt(self, w=8, d='{', foe=''):
        """a conveyor over spikes, carrying him back (or on)"""
        x, gy, lv = self.x, self.gy, self.lv
        self.gr(x, x + w + 5)
        lv.block(x + 3, gy - 1, x + 2 + w, gy - 1, '^')
        lv.block(x + 3, gy - 3, x + 2 + w, gy - 3, d).coins(x + 4, x + 1 + w, gy - 4)
        for f in foe:
            lv.put(x + 3 + w // 2, gy - 7, f)
        self.x += w + 6
        return self

    def icicles(self, w=10, foe=''):
        """a low roof, spikes hanging from it: walk (or slide) under"""
        x, gy, lv = self.x, self.gy, self.lv
        self.gr(x, x + w + 3)
        lv.block(x + 2, gy - 6, x + w + 1, gy - 4)
        for i in range(x + 3, x + w + 1, 2):
            lv.put(i, gy - 3, 'V')
        lv.coins(x + 3, x + w, gy - 1)
        for f in foe:
            lv.put(x + 2 + w // 2, gy - 1, f)
        self.x += w + 4
        return self

    def trench(self, w=6, foe=''):
        """a trench, three down, flamethrowers along its floor burning up
        past its top: over it, between them"""
        x, gy, lv = self.x, self.gy, self.lv
        fl = min(gy + 3, ROWS - 1)             # (as deep as the level goes)
        self.gr(x, x + 1)
        self.gr(x + 2, x + 1 + w, fl)
        for i in range(0, w, 2):
            lv.put(x + 2 + i, fl, 'J')
        lv.coins(x + 3, x + w, gy - 4)
        for f in foe:
            lv.put(x + 2 + w // 2, gy - 6, f)
        self.gr(x + 2 + w, x + 4 + w)
        self.x += w + 5
        return self

    def gate(self, w=7):
        """a way under a wall that goes to the top: flamethrowers in its
        roof and its floor, burning in turn -- under the ones from above,
        over (flying) the ones from below"""
        x, gy, lv = self.x, self.gy, self.lv
        self.gr(x, x + w + 3)
        lv.block(x + 2, 1, x + 1 + w, gy - 6)
        for i in range(1, w, 3):
            lv.put(x + 2 + i, gy - 6, 'L').put(x + 2 + i, gy, 'J')
        lv.coins(x + 3, x + w, gy - 4, 3)
        self.x += w + 4
        return self

    def heart(self):
        x, gy, lv = self.x, self.gy, self.lv
        self.gr(x, x + 5)
        lv.plat(x + 1, x + 4, gy - 3, coins=False).put(x + 2, gy - 4, 'h')
        self.x += 6
        return self

    def done(self):
        """the door at the end; the level cut to its width; a roof, what's
        to look at, the coins only flying gets"""
        lv, x, gy = self.lv, self.x, self.gy
        w = (x + 9 + 15) // 16 * 16
        assert w <= 256, (lv.name, w)
        lv.w = w
        lv.g = [r[:w] for r in lv.g]
        self.gr(x, w - 1)
        lv.put(w - 3, gy - 1, 'D').put(w - 6, gy - 1, '>')
        if self.roof:
            ceiling(lv, 0, w - 1, rows=self.roof[0], icicles=self.roof[1], seed=self.seed)
        decorate(lv, self.seed)
        return lv


def decorate(lv, seed):
    """what's to look at, scattered: on the ground's top (where nothing
    is, and nothing above it either); in the sky; hanging from a ceiling"""
    rnd = random.Random(seed)
    g, t = lv.g, lv.t
    for x in range(lv.w):
        for y in range(1, ROWS - 1):
            if g[y][x] == ' ' and g[y + 1][x] in SOLIDS and g[y + 1][x] not in '{}xXZ' and \
               g[y + 1][x] not in 'JL' and g[y - 1][x] == ' ' and rnd.random() < 0.22:
                c = rnd.choice(t['deco'])
                if c == 'i':           # (a pillar: up from the ground, 2 or 3)
                    h = rnd.choice((2, 3))
                    if all(g[y - k][x] == ' ' for k in range(h + 1)):
                        for k in range(h):
                            g[y - k][x] = 'i'
                elif c != 'x':         # (crates aren't scattered: they're solid)
                    g[y][x] = c
    if t['sky']:
        for x in range(2, lv.w - 2):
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


def ceiling(lv, x0, x1, rows=2, icicles=0.0, seed=0):
    """a ceiling, rows thick (the cave's, the castle's): spikes hanging
    from it here and there, over nothing he'd stand under to jump"""
    rnd = random.Random(seed)
    for y in range(rows):
        for x in range(x0, x1 + 1):
            if lv.g[y][x] == ' ':
                lv.g[y][x] = lv.t['ground'] if lv.t['ground'] != '#' else 'B'
    for x in range(x0, x1 + 1):
        if rnd.random() < icicles and lv.g[rows][x] == ' ' and \
           all(lv.g[y][x] == ' ' for y in range(rows, 14)):
            lv.g[rows][x] = 'V'


# ---- the levels: flying from the first, harder as they go ----

def lv1():      # running, a jump, then the ears: a wall, a wide pit
    b = B("First Flight", 'meadow', seed=101)
    b.flat(10, 'w').gap(3).flat(6).wall(5, item='k').flat(8, 'w').gap(7, 'f')
    b.flat(6).high(7).flat(8, 'b').gap(8).flat(6, 'w')
    return b.done()


def lv2():      # blocks that fall
    b = B("Crumble Lane", 'meadow', seed=102)
    b.flat(8, 'w').crumbles(5).flat(6, 'b').gap(6, 'f').crumbles(8, 'f')
    b.flat(6).stairs(3).flat(6, 'w').high(8, item='k').drop(6).flat(6)
    b.gap(9, 'F').flat(8, 'wb').heart().crumbles(10, 'f').flat(6, 'w')
    return b.done()


def lv3():      # under the hill: the key's down a hole
    b = B("Under the Hill", 'meadow', gy=13, seed=103)
    b.flat(8, 'w').gap(4).flat(6, 'b').low(item='k').flat(8, 'wf').wall(4)
    b.flat(6).gap(8, 'F').flat(6, 'b').high(8, item='h').crumbles(6)
    b.flat(8, 'ww').low().flat(6, 'b')
    return b.done()


def lv4():      # out over the clouds
    b = B("Drone Sky", 'sky', gy=15, seed=104)
    b.flat(6).islands(3, 5, foe='ff').flat(4).gap(9, 'F', key=True).flat(6, 'w')
    b.islands(4, 6, dys=(0, -3, -1, 1), foe='fUf').flat(6, 'b').high(9, item='h')
    b.gap(10, 'FU').flat(4).crumbles(7, 'f').flat(6, 'w')
    return b.done()


def lv5():      # the caves: bats, holes, hanging spikes
    b = B("Bat Hollow", 'cave', gy=14, roof=(2, 0.2), seed=105)
    b.flat(8, 'b').icicles(8).flat(4).low(item='k', foe='v').flat(6, 'w')
    b.cliff(5, foe='vv').flat(6, 'b').gap(7, 'U').drop(3).crumbles(6)
    b.flat(6, 'w').trench(5).flat(4).islands(3, 5, foe='UvU').flat(8, 'bw')
    return b.done()


def lv6():      # deeper: falling stairs, a key under, a key over
    b = B("Echo Caverns", 'cave', gy=14, roof=(1, 0.15), seed=106)
    b.flat(6, 'w').stairs(2, rise=2, foe='v').flat(6, 'b').drop(4).flat(4)
    b.gap(8, 'U', key=True).flat(6, 'w').low(item='h', foe='b').flat(4)
    b.islands(4, 5, dys=(0, 1, -2, 0), foe='vUvU').flat(6).gate(7).flat(4).icicles(10, 'w')
    b.flat(4).crumbles(8, 'v').flat(6, 'bb')
    return b.done()


def lv7():      # long ways over: wide drones
    b = B("Windy Gaps", 'meadow', seed=107)
    b.flat(8, 'w').gap(10, 'F').flat(6, 'b').stairs(3, foe='f').flat(4)
    b.high(6, item='k').drop(6).flat(4, 'w').gap(11, 'FF').flat(6)
    b.wall(7, foe='f').flat(6, 'ww').crumbles(9, 'F').flat(6, 'b').heart()
    b.gap(8, 'Ff').flat(8, 'wb')
    return b.done()


def lv8():      # a keep: ladders and walls, a moat of spikes
    b = B("The Old Keep", 'castle', seed=108)
    b.flat(8, 'w').ladder(6, item='k').flat(6, 'b').spikes(8, 'vv').flat(4)
    b.wall(8, foe='v').flat(6, 'w').cliff(4, ledge=True).flat(6, 'bb')
    b.gap(7, 'U').flat(4).high(9, item='h').drop(4).flat(6, 'w').ladder(7, item='k')
    b.flat(8, 'wb')
    return b.done()


def lv9():      # its walls: up the battlements, over the drops
    b = B("Battlements", 'castle', seed=109, roof=(1, 0.1))
    b.flat(6, 'w').cliff(6, ledge=True, foe='v').flat(6, 'b').crumbles(7, 'f')
    b.flat(4).gap(9, 'FU', key=True).flat(6, 'w').drop(6).spikes(10, 'vvf')
    b.flat(6, 'b').cliff(5, foe='vv').flat(6, 'ww').stairs(2, rise=2)
    b.flat(6, 'b').drop(5).flat(8, 'wb')
    return b.done()


def lv10():     # under the keep: rooms down holes
    b = B("Dungeon Deep", 'castle', gy=12, roof=(1, 0.2), seed=110)
    b.flat(8, 'w').low(item='k', foe='w').flat(6, 'b').icicles(8, 'b')
    b.flat(4).gap(8, 'U').flat(6, 'w').trench(7).flat(4).low(item='k', foe='v').flat(4)
    b.crumbles(8, 'v').flat(6, 'bw').gate(7).flat(4).low(item='h').flat(6, 'w')
    return b.done()


def lv11():     # the factory: belts, falling blocks, drones
    b = B("Gear Works", 'factory', roof=(1, 0.0), seed=111)
    b.flat(8, 'w').belt(7, foe='f').flat(4).trench(5).flat(4).crumbles(6, 'f').flat(6, 'b')
    b.belt(8, '}', 'f').flat(6, 'w').high(8, item='k').gap(9, 'F').flat(6, 'bb')
    b.stairs(3, foe='f').flat(6, 'w').drop(6).gate(7).flat(4).belt(9, foe='F').flat(6, 'wb').heart()
    return b.done()


def lv12():     # up the chimneys
    b = B("Smokestacks", 'factory', roof=(1, 0.0), seed=112)
    b.flat(6, 'w').cliff(6, ledge=True, foe='vv').flat(6, 'b').wall(5, foe='f')
    b.flat(4).gap(10, 'FF', key=True).flat(6, 'w').drop(6).trench(7, 'f').flat(4)
    b.cliff(7, ledge=True, foe='vvv').flat(6, 'bw').high(8, item='k').flat(4)
    b.drop(7).gate(10).flat(4).belt(8, '}', 'f').flat(8, 'wb')
    return b.done()


def lv13():     # the line: belts over spikes, bats rising
    b = B("Assembly Line", 'factory', gy=15, roof=(1, 0.0), seed=113)
    b.flat(6, 'b').belt(9, foe='f').flat(4).trench(7).flat(4).islands(3, 6, foe='UfU').flat(6, 'w')
    b.spikes(10, 'vfv').flat(6, 'bb').crumbles(8, 'F', key=True).flat(4)
    b.belt(10, '}', 'F').flat(6, 'w').heart().gate(10).flat(4).gap(9, 'UU').flat(8, 'wb')
    return b.done()


def lv14():     # high up: islands far apart
    b = B("Cloud Nine", 'sky', gy=14, seed=114)
    b.flat(6).islands(3, 8, foe='FUF').flat(4, 'w').high(9, item='k')
    b.crumbles(10, 'F').flat(6, 'b').islands(4, 7, dys=(0, -2, 1, -1), foe='fUfU', key=True)
    b.flat(6, 'w').gap(11, 'FF').flat(8, 'wb')
    return b.done()


def lv15():     # the sky's fortress: walls in the clouds
    b = B("Sky Fortress", 'sky', seed=115)
    b.flat(6, 'w').wall(8, foe='f').flat(4).gap(9, 'UU').flat(6, 'b')
    b.cliff(6, ledge=True, foe='vv').flat(6, 'w').crumbles(9, 'F', key=True).flat(4)
    b.wall(7, item='k', foe='f').drop(6).flat(6, 'bb').islands(3, 7, foe='UFU')
    b.flat(6, 'w').heart().gap(10, 'FU').flat(8, 'wb')
    return b.done()


def lv16():     # nothing stays put
    b = B("Crumble Canyon", 'meadow', gy=15, seed=116)
    b.flat(6, 'w').crumbles(10, 'f').flat(4).stairs(3, foe='f').flat(4, 'b')
    b.crumbles(11, 'F', key=True).flat(4).drop(4).flat(4).stairs(2, rise=3)
    b.flat(6, 'w').low(item='h', foe='w').flat(4).crumbles(9, 'fU').flat(6, 'bw')
    b.gap(10, 'F').flat(8, 'wb')
    return b.done()


def lv17():     # the deep hollows
    b = B("Hollow Depths", 'cave', gy=12, roof=(1, 0.2), seed=117)
    b.flat(6, 'b').low(item='k', foe='b').flat(4).gap(8, 'U').flat(6, 'w')
    b.icicles(10, 'b').flat(4).trench(7).flat(4).low(item='k', foe='v').flat(4, 'w').crumbles(8, 'v')
    b.flat(6, 'bb').islands(3, 6, foe='UvU').flat(6).gate(10).flat(4).low(item='h').flat(6, 'wb')
    return b.done()


def lv18():     # the factory's worst
    b = B("Iron Gauntlet", 'factory', roof=(1, 0.0), seed=118)
    b.flat(6, 'w').belt(9, foe='F').flat(4).cliff(6, ledge=True, foe='vv').flat(4, 'b')
    b.crumbles(9, 'fU', key=True).flat(4).drop(6).trench(9, 'f').flat(4).spikes(12, 'vfvf').flat(6, 'ww')
    b.stairs(3, foe='f').flat(4, 'b').gap(11, 'FF').flat(4).wall(6, item='k', foe='f')
    b.drop(6).gate(10).flat(4).belt(10, '}', 'F').flat(6, 'bw').heart().flat(8, 'wb')
    return b.done()


def lv19():     # the storm: the hardest flying
    b = B("Storm Peaks", 'sky', gy=16, seed=119)
    b.flat(6, 'w').gap(11, 'FU').flat(4).cliff(7, ledge=True, foe='vv').flat(4)
    b.islands(4, 8, dys=(0, -1, 1, 0), foe='FUFU', key=True).flat(4, 'b')
    b.crumbles(11, 'FU').flat(4).high(9, item='k').drop(4).flat(4)
    b.gap(11, 'FF').flat(6, 'wb').heart().islands(3, 8, foe='UFU').flat(8, 'wb')
    return b.done()


def lv20():     # the last: a little of everything, three keys
    b = B("The Last Door", 'castle', gy=14, roof=(1, 0.1), seed=120)
    b.flat(6, 'w').low(item='k', foe='w').flat(4).cliff(5, foe='vv').flat(4, 'b')
    b.crumbles(9, 'F').flat(4).gap(10, 'FU', key=True).flat(6, 'ww').drop(5)
    b.spikes(10, 'vfv').flat(6, 'b').gate(7).flat(4).stairs(3, foe='f').flat(4).high(8, item='h')
    b.gap(11, 'FF').flat(4).wall(7, item='k', foe='f').flat(8, 'wbw')
    return b.done()


for f in (lv1, lv2, lv3, lv4, lv5, lv6, lv7, lv8, lv9, lv10,
          lv11, lv12, lv13, lv14, lv15, lv16, lv17, lv18, lv19, lv20):
    f()


# ---- the check: every key and the door reachable from the start ----

def reach(lv, flaps=True):
    """where he can stand (tiles: the row he's in), and every tile he
    touches getting about -- walking, climbing, and the moves agsim.py
    steps (with flaps, or without)"""
    gr = agsim.Grid(lv.g, lv.w)
    strats = agsim.strategies(flaps)

    def stand(x, y):
        if y >= ROWS or y < 0 or gr.solid(x, y) or gr.at(x, y) in '^V':
            return False
        if gr.at(x, y) == 'H':
            return True
        b = gr.at(x, y + 1)
        return b in SOLIDS or b in '=H'

    start = [(x, y) for y in range(ROWS) for x in range(lv.w) if lv.g[y][x] == 'P'][0]
    seen, todo, touched = {start}, [start], {start}
    while todo:
        x, y = todo.pop()
        nxt = []
        for d in (-1, 1):                       # (a step along, or off a ledge: falling)
            if stand(x + d, y):
                nxt.append((x + d, y))
        if gr.at(x, y) == 'H' or gr.at(x, y + 1) == 'H':    # (a ladder)
            if gr.at(x, y - 1) == 'H' or (gr.at(x, y) == 'H' and not gr.solid(x, y - 1)):
                nxt.append((x, y - 1))
            if gr.at(x, y + 1) == 'H':
                nxt.append((x, y + 1))
        for s in strats:
            t = set()
            p = agsim.fly(gr, x, y, s, t)
            if p:
                nxt.append(p)
                touched |= t
        for p in nxt:
            if p not in seen and 0 <= p[0] < lv.w and 0 <= p[1] < ROWS and stand(*p):
                seen.add(p)
                todo.append(p)
                touched.add(p)
    return seen, touched


def check(lv):
    seen, touched = reach(lv)
    for y in range(ROWS):
        for x in range(lv.w):
            c = lv.g[y][x]
            if c == 'k' and (x, y) not in touched:
                raise SystemExit('mkaglevels: %s: the key at %d, %d out of reach' % (lv.name, x, y))
            if c == 'D' and (x, y) not in seen:
                raise SystemExit('mkaglevels: %s: the door at %d, %d out of reach' % (lv.name, x, y))
    return seen, touched


def hide(lv, seen, most=5):
    """coins where only flying gets him -- where he can stand, then, that
    no jump reaches; a few, apart, a coin or three each"""
    jump, _ = reach(lv, flaps=False)
    spots = sorted((x, y) for x, y in seen - jump
                   if 2 <= y <= 17 and lv.g[y][x] == ' ')
    placed, last = 0, -99
    for x, y in spots:
        if placed == most or x - last < 24 or x < 6 or x > lv.w - 6:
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
    out = ['/* aglevels.h: made by mkaglevels.py (its pieces, placed) */',
           '#define NLEVEL\t%d' % len(LEVELS),
           'static const struct blev {',
           '\tconst char *name;',
           '\tshort w;',
           '\tchar theme;\t\t/* (its platforms\' look: 0 meadow, 1 cave, 2 castle, 3 factory, 4 sky) */',
           '\tconst char *row[%d];\t/* (runs: ~, its length + 32, the character) */' % ROWS,
           '} levels[NLEVEL] = {']
    for lv in LEVELS:
        rows = lv.rows()
        assert not any('~' in r for r in rows), lv.name
        assert sum(r.count('P') for r in rows) == 1, lv.name
        assert sum(r.count('D') for r in rows) >= 1, lv.name
        assert sum(r.count('k') for r in rows) >= 1, lv.name
        assert lv.w % 16 == 0 and lv.w >= 32 and lv.w <= 256, lv.name
        foes = sum(r.count(c) for r in rows for c in 'wbfvFU')
        assert foes + sum(r.count(c) for r in rows for c in 'JL') <= 48, (lv.name, foes)  # (NMOB)
        seen, _ = check(lv)
        n = hide(lv, seen)
        rows = lv.rows()
        sys.stderr.write('%-16s %3d wide, %2d foes, %d keys, %d hidden\n' % (
            lv.name, lv.w, foes, sum(r.count('k') for r in rows), n))
        out.append('\t{ "%s", %d, %d, {' % (lv.name, lv.w, lv.t['n']))
        for r in rows:
            assert unruns(runs(r), lv.w) == r, lv.name
            out.append('\t\t"%s",' % runs(r).replace('\\', '\\\\').replace('"', '\\"'))
        out.append('\t} },')
    out.append('};')
    print('\n'.join(out))


if __name__ == '__main__':
    main()
