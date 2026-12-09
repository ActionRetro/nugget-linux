#!/usr/bin/env python3
"""Super Action Guy's levels (actionguy.c's aglevels.h), built from pieces placed by
column and row (20 rows; the ground's top row 17 unless said), so no row's
spaces are counted by hand. A level is as wide as its last piece, rounded
up to 16 columns (the camera's step is half the screen: 16).

Characters (actionguy.c's): # ground (grass), B stone, x crate, = a platform
you jump up through, H ladder, ^ spikes, s spring, o coin, k key (all of
them open the door), h heart (a life), D the door, P where he starts;
foes: w blob, b beetle (walk), f drone (flies to and fro), v bat (up and
down); and only to look at: " grass, , flowers, m mushroom, > sign.

  mkaglevels.py > aglevels.h"""

ROWS = 20
LEVELS = []


class L:
    def __init__(self, name, w):
        self.name = name
        self.w = w
        self.g = [[' '] * w for _ in range(ROWS)]
        LEVELS.append(self)

    def put(self, x, y, c):
        self.g[y][x] = c
        return self

    def ground(self, x0, x1, top=17, c='#'):
        for y in range(top, ROWS):
            for x in range(x0, x1 + 1):
                self.g[y][x] = c
        return self

    def block(self, x0, y0, x1, y1, c='B'):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.g[y][x] = c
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


# 1: running, jumping, a pit, a blob; one key
(L("Green Meadow", 48)
 .ground(0, 15).ground(19, 47)
 .plat(9, 15, 14).plat(30, 35, 14).plat(13, 19, 11).plat(29, 34, 11)
 .plat(38, 42, 11, coins=False).plat(34, 39, 8)
 .put(40, 10, 'k').put(1, 16, 'P').put(45, 16, 'D').put(25, 16, 'w')
 .put(4, 16, ',').put(8, 16, '"').put(12, 16, 'm').put(23, 16, '>').put(33, 16, '"')
 .put(41, 16, ','))

# 2: ladders, a spring, spikes; two keys
(L("Ladder Hill", 64)
 .ground(0, 63)
 .block(13, 12, 22, 16, '#').ladder(12, 12, 16)
 .plat(14, 20, 9).plat(25, 29, 12, coins=False).put(27, 11, 'k')
 .put(33, 16, 's').plat(31, 37, 10)
 .put(39, 16, '^').put(40, 16, '^').coins(44, 48, 16)
 .ladder(57, 3, 16).plat(52, 56, 3, coins=False).put(54, 2, 'k')
 .put(1, 16, 'P').put(61, 16, 'D').put(27, 16, 'w').put(46, 16, 'b')
 .put(5, 16, ',').put(9, 16, 'm').put(24, 16, '"').put(51, 16, '>').put(59, 16, '"'))

# 3: pits all the way, platforms, drones
(L("Sky Bridges", 80)
 .ground(0, 9).ground(14, 19).ground(24, 27, top=15).ground(32, 38)
 .plat(42, 47, 14).plat(51, 55, 12, coins=False).ground(59, 64, top=15).ground(69, 79)
 .plat(26, 31, 11).coins(15, 18, 16).coins(33, 37, 16).coins(60, 63, 14)
 .put(53, 11, 'k').put(29, 10, 'h')
 .put(21, 12, 'f').put(45, 10, 'f').put(66, 11, 'f').put(35, 16, 'w')
 .put(1, 16, 'P').put(77, 16, 'D')
 .put(4, 16, '"').put(7, 16, ',').put(16, 16, 'm').put(71, 16, ','))

# 4: stone towers, bats, spikes under a bridge; two keys
(L("Stone Keep", 80)
 .ground(0, 79)
 .block(20, 8, 27, 16).ladder(19, 8, 16).put(24, 7, 'k').coins(21, 26, 6)
 .block(28, 13, 29, 16).block(37, 13, 37, 16)	# (no one-wide well by the tower)
 .plat(30, 36, 13).block(30, 16, 36, 16, '^')
 .block(44, 11, 50, 16).ladder(43, 11, 16).coins(45, 49, 10)	# (its ladder on the near side: from the far,
								 # the ground by the bridge was a dead end)
 .plat(52, 58, 8, coins=False).put(55, 7, 'k').coins(53, 57, 6)
 .put(40, 12, 'v').put(60, 9, 'v').put(33, 12, 'b').put(64, 16, 'w').put(70, 16, 'b')
 .put(1, 16, 'P').put(77, 16, 'D')
 .put(5, 16, '!').put(12, 16, '"').put(42, 16, 'm').put(74, 16, ','))

# 5: up and up: ladders, springs, everything; three keys
(L("The Climb", 64)
 .ground(0, 63)
 .ladder(6, 5, 16).plat(7, 12, 5, coins=False).put(10, 4, 'k').coins(8, 12, 16)
 .put(16, 16, 's').plat(14, 20, 10).plat(22, 27, 7, coins=False).put(25, 6, 'k')
 .block(30, 13, 34, 16).plat(35, 40, 13).block(35, 16, 40, 16, '^').block(41, 13, 45, 16)
 .put(38, 9, 'f').put(32, 12, 'h')
 .ladder(48, 4, 16).plat(49, 56, 4, coins=False).put(53, 3, 'k').coins(50, 55, 16)
 .put(52, 8, 'v').put(43, 12, 'w').put(58, 16, 'b')
 .put(1, 16, 'P').put(61, 16, 'D')
 .put(3, 16, '"').put(21, 16, ',').put(27, 16, 'm').put(59, 16, '"'))


def main():
    print('/* aglevels.h: made by mkaglevels.py (its pieces, placed) */')
    print('#define NLEVEL\t%d' % len(LEVELS))
    print('static const struct blev {')
    print('\tconst char *name;')
    print('\tconst char *row[%d];' % ROWS)
    print('} levels[NLEVEL] = {')
    for lv in LEVELS:
        rows = lv.rows()
        assert sum(r.count('P') for r in rows) == 1, lv.name
        assert sum(r.count('D') for r in rows) >= 1, lv.name
        assert sum(r.count('k') for r in rows) >= 1, lv.name
        assert lv.w % 16 == 0 and lv.w >= 32, lv.name
        print('\t{ "%s", {' % lv.name)
        for r in rows:
            print('\t\t"%s",' % r.replace('\\', '\\\\').replace('"', '\\"'))
        print('\t} },')
    print('};')


main()
