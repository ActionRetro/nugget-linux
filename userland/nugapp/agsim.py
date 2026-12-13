"""Super Action Guy's moves, as actionguy.c's guy_step makes them, for
mkaglevels.py's check: from each place he can stand, jumps and walks off
edges -- held or let go across, a full jump or a hop, up to 3 flaps (at
the top of a rise, or falling) -- stepped as the game steps them, at
walking speed (no Shift): where each lands, what it touches on the way.
Spikes, the bottom, and walls are met as the game meets them; foes aren't
(they move: the levels are made to be got past)."""

ROWS = 20
BW, BH = 10, 12
ACC, AIRACC, FRIC, MAXV = 4, 3, 5, 36
GRAV, JUMPV, CUTV, MAXFALL = 6, 112, 40, 90
FLAPV, FLAP_N, FLAP_HOLD = 84, 3, 14
SOLIDS = set('#BxMRIKC{}XYZWJL')


class Grid:
    def __init__(self, g, w):
        self.g, self.w = g, w

    def at(self, x, y):
        if x < 0 or x >= self.w:
            return '#'
        if y < 0 or y >= ROWS:
            return ' '
        return self.g[y][x]

    def solid(self, x, y):
        return self.at(x, y) in SOLIDS

    def ladder_top(self, x, y):
        return self.at(x, y) == 'H' and self.at(x, y - 1) != 'H'

    def floor_at(self, px, py):
        x, y = px >> 4, py >> 4
        c = self.at(x, y)
        return c in SOLIDS or c == '=' or self.ladder_top(x, y)

    def box_solid(self, x0, y0, x1, y1):
        for y in range(y0 >> 4, (y1 >> 4) + 1):
            for x in range(x0 >> 4, (x1 >> 4) + 1):
                if self.at(x, y) in SOLIDS:
                    return True
        return False

    def standable(self, x0, x1, py):
        return self.floor_at(x0, py) or self.floor_at(x1, py)


# the ways he goes, each: (across: -1, 0, 1; jump: 0 none -- walk off --, 1 a
# full one, 2 a hop; across held from this step, to this one (0: on); flaps;
# a flap when falling this fast or more -- 0 at the top)
def strategies(flaps=True):
    out = []
    fl = [(nf, trig) for nf in range(1, FLAP_N + 1) for trig in (0, 48)] if flaps else []
    for d in (-1, 1):
        for a, b in ((0, 0), (0, 6), (0, 12), (0, 20), (0, 32), (0, 48)):
            out.append((d, 1, a, b, 0, 0))
            out.append((d, 0, a, b, 0, 0))
            out.append((d, 2, a, b, 0, 0))
            for nf, trig in fl:
                out.append((d, 1, a, b, nf, trig))
                out.append((d, 0, a, b, nf, trig))
        for a, b in ((20, 0), (20, 36), (40, 0), (40, 56), (60, 0), (60, 76)):   # (up first, then over)
            for nf, trig in fl:
                if trig == 0:
                    out.append((d, 1, a, b, nf, trig))
    for nf, trig in [(0, 0)] + fl:
        out.append((0, 1, 0, 0, nf, trig))
    return out


def fly(gr, sx, sy, strat, touched=None):
    """from standing on (sx, sy) -- its tile; the row under it his floor --
    the way strat goes: where he lands (a tile, as sx, sy), or None"""
    d, jmp, a, b, nf, trig = strat
    px = sx * 16 - 9 if d < 0 else sx * 16 + 15 if d > 0 else sx * 16 + 3
    if not gr.standable(px, px + BW - 1, (sy + 1) * 16):
        px = sx * 16 + 3
    bx, by = px << 4, ((sy + 1) * 16 - BH) << 4
    bvx = bvy = 0
    on_ground = True
    flaps = flap_t = 0
    held = False               # (the key down: a flap's a fresh press)
    hold_left = 0
    left_ground = False
    for step in range(260):
        if flap_t:
            flap_t -= 1
        across = d if step >= a and (b == 0 or step < b) else 0
        if step == 0 and jmp:
            hold_left = 1000 if jmp == 1 else 4
            jump = True
        else:
            # (to flap: the key let go a step first, then pressed again)
            if hold_left and not on_ground and flaps < nf and bvy >= trig - 12 and not flap_t:
                hold_left = 0
            jump = hold_left > 0
        if hold_left:
            hold_left -= 1
        fpress = False
        if not on_ground and flaps < nf and not jump and not held and bvy >= trig:
            fpress = jump = True
            hold_left = FLAP_HOLD
        if on_ground:
            bvx += ACC * across if across else 0
        elif across:
            bvx += AIRACC * across
        if not across:
            bvx = bvx - FRIC if bvx > FRIC else bvx + FRIC if bvx < -FRIC else 0
        bvx = max(-MAXV, min(MAXV, bvx))
        if step == 0 and jmp:
            bvy = -JUMPV
            on_ground = False
        elif fpress:
            bvy = -FLAPV
            flaps += 1
            flap_t = FLAP_HOLD
        if not jump and not flap_t and bvy < -CUTV:
            bvy = -CUTV
        held = jump
        bvy = min(bvy + GRAV, MAXFALL)
        nx = bx + bvx
        if gr.box_solid(nx >> 4, by >> 4, (nx >> 4) + BW - 1, (by >> 4) + BH - 1):
            nx = (((((nx >> 4) + BW - 1) >> 4) * 16 - BW) << 4) if nx > bx else (((nx >> 4 >> 4) + 1) * 16) << 4
            bvx = 0
        bx = nx
        x0, x1 = bx >> 4, (bx >> 4) + BW - 1
        oy = (by >> 4) + BH
        ny = by + bvy
        if bvy > 0:
            y = (oy + 15) & ~15
            while y <= (ny >> 4) + BH:
                if gr.standable(x0, x1, y):
                    ny = (y - BH) << 4
                    bvy = 0
                    break
                y += 16
        elif bvy < 0 and gr.box_solid(x0, ny >> 4, x1, ny >> 4):
            ny = ((((ny >> 4) >> 4) + 1) * 16) << 4
            bvy = 0
        by = ny
        on_ground = bvy >= 0 and not (((by >> 4) + BH) & 15) and gr.standable(x0, x1, (by >> 4) + BH)
        if (by >> 4) > ROWS * 16 + 8:
            return None
        yy0, yy1 = by >> 4, (by >> 4) + BH - 1
        for ty in range(yy0 >> 4, (yy1 >> 4) + 1):
            for tx in range(x0 >> 4, (x1 >> 4) + 1):
                c = gr.at(tx, ty)
                if c == '^' and yy1 >= ty * 16 + 8:
                    return None
                if c == 'V' and yy0 < ty * 16 + 8:
                    return None
                if touched is not None:
                    touched.add((tx, ty))
        if not on_ground:
            left_ground = True
        elif left_ground or (step > 0 and jmp == 0 and not left_ground and step > 40):
            if not left_ground:
                return None    # (walked along, never off: the walk's own)
            cx = ((bx >> 4) + BW // 2) >> 4
            return (cx, ((by >> 4) + BH >> 4) - 1)
    return None
