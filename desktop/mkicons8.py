#!/usr/bin/env python3
"""
The color desktop's icons (nugdesk8, -DCOLOR8: the LC 575 / Color Classic,
the PowerPC card): 32x32, a byte a pixel in the desktop's palette
(userland/nugpal8.h), drawn here in the manner of Mac OS 8's Platinum --
faces lit from the top left, a darker edge at the bottom right, dark
outlines, colors from the 8-bit palette's cube and grays. The 1-bit
Macs keep their own (nugdesk.c's make_icons, mkwmicons.py).

../icons/NAME-color.png (32x32, its transparent pixels not the icon's)
takes the place of the one drawn here.

    ./mkicons8.py             write icons8.h
    ./mkicons8.py --sheet F   a contact sheet of them, F.png (4x, on the
                              desktop's gray and on white, selected too)

Order: nugdesk.c's I_ icons first (its enum), then the programs' as
wmicons.h has them (WMI_), then the color desktop's own extras (by name).
"""
import math
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
N = 32

# ---- the palette (nugpal8.h's, the same sums) ----


def pal8(i):
    lo = [0x11, 0x22, 0x44, 0x77]
    j = i if i < 128 else 255 - i
    if j < 16:
        k, h = (0x55, 0xFF) if j & 8 else (0, 0xAA)
        c = [h if j & 4 else k, h if j & 2 else k, h if j & 1 else k]
        if j == 6:
            c[1] = 0x55
    elif j < 20:
        c = [lo[j - 16]] * 3
    else:
        v = j - 20
        c = [v // 36 * 51, v // 6 % 6 * 51, v % 6 * 51]
    return tuple(255 - x for x in c) if i != j else tuple(c)


PAL = [pal8(i) for i in range(256)]
_near = {}


def near(c):
    if c not in _near:
        r, g, b = c
        _near[c] = min(range(256), key=lambda i: (r - PAL[i][0]) ** 2 * 3 +
                       (g - PAL[i][1]) ** 2 * 4 + (b - PAL[i][2]) ** 2 * 2)
    return _near[c]


def H(s):
    """'#RGB' or '#RRGGBB' as a tuple"""
    s = s.lstrip("#")
    if len(s) == 3:
        s = "".join(ch * 2 for ch in s)
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))


def mix(a, b, t):
    return tuple(round(a[k] + (b[k] - a[k]) * t) for k in range(3))


def lighter(c, t=0.45):
    return mix(c, (255, 255, 255), t)


def darker(c, t=0.4):
    return mix(c, (0, 0, 0), t)


BLACK = (0, 0, 0)
WHITE = (255, 255, 255)
LINE = H("#222")            # (outlines: near black, as Platinum's)

# ---- shapes: sets of pixels ----


def rect(x0, y0, x1, y1):
    return {(x, y) for y in range(y0, y1 + 1) for x in range(x0, x1 + 1)
            if 0 <= x < N and 0 <= y < N}


def poly(pts):
    """the pixels whose centers are inside the polygon (and its edges)"""
    out = set()
    n = len(pts)
    for y in range(N):
        for x in range(N):
            px, py = x + 0.5, y + 0.5
            inside = False
            for i in range(n):
                x0, y0 = pts[i]
                x1, y1 = pts[(i + 1) % n]
                if (y0 > py) != (y1 > py):
                    xc = x0 + (py - y0) * (x1 - x0) / (y1 - y0)
                    if px < xc:
                        inside = not inside
            if inside:
                out.add((x, y))
    return out


def ellipse(cx, cy, rx, ry=None):
    ry = rx if ry is None else ry
    return {(x, y) for y in range(N) for x in range(N)
            if ((x + 0.5 - cx) / rx) ** 2 + ((y + 0.5 - cy) / ry) ** 2 <= 1.0}


def line(x0, y0, x1, y1, w=1):
    out = set()
    n = max(abs(x1 - x0), abs(y1 - y0), 1) * 2
    for i in range(n + 1):
        x = x0 + (x1 - x0) * i / n
        y = y0 + (y1 - y0) * i / n
        for dy in range(w):
            for dx in range(w):
                px, py = round(x) + dx - w // 2, round(y) + dy - w // 2
                if 0 <= px < N and 0 <= py < N:
                    out.add((px, py))
    return out


def edge(s):
    """s's pixels with a side outside it"""
    return {(x, y) for (x, y) in s if any(q not in s for q in
            ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)))}


def grow(s):
    return s | {(x + dx, y + dy) for (x, y) in s for dx, dy in
                ((1, 0), (-1, 0), (0, 1), (0, -1))
                if 0 <= x + dx < N and 0 <= y + dy < N}


class Icon:
    def __init__(self):
        self.p = [[None] * N for _ in range(N)]

    def put(self, s, c):
        for (x, y) in s:
            if 0 <= x < N and 0 <= y < N:
                self.p[y][x] = c
        return self

    def px(self, x, y, c):
        if 0 <= x < N and 0 <= y < N:
            self.p[y][x] = c

    def grad(self, s, c0, c1, ax=0.0, ay=1.0):
        """s from c0 to c1 along (ax, ay)"""
        if not s:
            return self
        v = [x * ax + y * ay for (x, y) in s]
        lo, hi = min(v), max(v)
        for (x, y) in s:
            t = 0 if hi == lo else (x * ax + y * ay - lo) / (hi - lo)
            self.px(x, y, mix(c0, c1, t))
        return self

    def solid(self, s, base, lite=None, dark=None, out=LINE, grad=None):
        """Platinum's face: an outline, inside it a lit top and left edge
        and a shaded bottom and right, the base (or a gradient) between"""
        lite = lighter(base) if lite is None else lite
        dark = darker(base, 0.3) if dark is None else dark
        e = edge(s) if out else set()
        inner = s - e
        if grad:
            self.grad(inner, *grad)
        else:
            self.put(inner, base)
        ie = edge(inner)
        for (x, y) in ie:
            if (x - 1, y) not in inner or (x, y - 1) not in inner:
                self.px(x, y, lite)
            elif (x + 1, y) not in inner or (x, y + 1) not in inner:
                self.px(x, y, dark)
        if out:
            self.put(e, out)
        return self

    def outline(self, s, c=LINE):
        return self.put(edge(s), c)

    def mask(self):
        return [[self.p[y][x] is not None for x in range(N)] for y in range(N)]


# a tiny 3x5 font for labels on icons
FONT = {
    "0": "111101101101111", "1": "010110010010111", "2": "111001111100111",
    "3": "111001111001111", "4": "101101111001001", "5": "111100111001111",
    "6": "111100111101111", "7": "111001010010010", "8": "111101111101111",
    "9": "111101111001111", "C": "111100100100111", "P": "110101110100100",
    "U": "101101101101111", "A": "010101111101101", "W": "101101111111101",
}


def text(ic, x, y, s, c):
    for ch in s:
        g = FONT[ch]
        for i, v in enumerate(g):
            if v == "1":
                ic.px(x + i % 3, y + i // 3, c)
        x += 4

# ---- the 1-bit icons (wmicons.h), for the few drawn over their own ----


def wm_bits():
    h = open(os.path.join(HERE, "microwindows/src/nanox/wmicons.h")).read()
    names = re.findall(r"\tWMI_(\w+),?\n", h[:h.index("};")])
    names = [n for n in names if n != "COUNT"]
    body = h[h.index("wm_icons[WMI_COUNT][64] = {"):h.index("wm_masks")]
    nums = [int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]+)", body)]
    out = {}
    for k, n in enumerate(names):
        rows = []
        for y in range(N):
            v = nums[k * 64 + y * 2] << 16 | nums[k * 64 + y * 2 + 1]
            rows.append([(v >> (31 - x)) & 1 for x in range(N)])
        out[n] = rows
    return names, out


WM_NAMES, WM = wm_bits()


def bits_of(name, region=None):
    """the 1-bit icon's black pixels, as a shape"""
    b = WM[name]
    return {(x, y) for y in range(N) for x in range(N) if b[y][x] and
            (region is None or (x, y) in region)}

# ---- the icons ----

# Platinum's colors
PERI = H("#99f")            # (the folder's periwinkle)
PERI_L = H("#ccf")
PERI_D = H("#66c")
PERI_LN = H("#336")
GRAY_F = H("#ddd")          # (a platinum face)
GRAY_L = H("#eee")
GRAY_M = H("#bbb")
GRAY_D = H("#888")
GRAY_DD = H("#555")
SCREEN = H("#36c")          # (a screen's blue)
YELLOW = H("#fc3")
RED = H("#c00")
GREEN = H("#0c0")


def folder(ic=None):
    ic = ic or Icon()
    tab = poly([(1, 6), (3, 4), (12, 4), (14, 6), (14, 9), (1, 9)])
    ic.solid(tab, PERI, PERI_L, PERI_D, PERI_LN)
    body = rect(0, 8, 31, 27)
    ic.solid(body, PERI, PERI_L, PERI_D, PERI_LN, grad=(PERI_L, PERI, 0.3, 1))
    # the front flap's crease, a lit line under it
    ic.put(rect(1, 11, 30, 11), PERI_D)
    ic.put(rect(1, 12, 30, 12), PERI_L)
    return ic


def page(ic=None, paper=WHITE):
    ic = ic or Icon()
    s = poly([(5, 1), (20, 1), (27, 8), (27, 31), (5, 31)])
    ic.solid(s, paper, WHITE, H("#ccc"), LINE)
    ear = poly([(20, 1), (27, 8), (20, 8)])
    ic.put(ear, H("#ddd"))
    ic.put(edge(ear) & {(x, y) for (x, y) in ear if x == 20 or y == 7}, LINE)
    ic.put(line(20, 1, 26, 7), LINE)
    ic.put(rect(20, 2, 20, 7), LINE)
    ic.put(rect(20, 7, 26, 7), LINE)
    return ic


def doc():
    ic = page()
    # a document's: a picture, a colored mark (it isn't text)
    ic.solid(rect(9, 12, 23, 25), H("#9cf"), H("#cff"), H("#69c"), H("#336"))
    ic.put(poly([(10, 25), (14, 18), (18, 25)]), H("#393"))
    ic.put(poly([(14, 25), (19, 16), (23, 25)]), H("#063"))
    ic.put(ellipse(19.5, 15.5, 1.6), H("#ff3"))
    return ic


def text_doc():
    ic = page()
    for i, y in enumerate(range(11, 28, 3)):
        ic.put(rect(9, y, 16 if y >= 26 else 23, y), H("#555") if i else H("#36c"))
    return ic


def app():
    """Platinum's application: a diamond, a hand's pencil on it"""
    ic = Icon()
    d = poly([(16, 1), (31, 16), (16, 31), (1, 16)])
    ic.solid(d, H("#99c"), H("#ccf"), H("#669"), H("#336"),
             grad=(H("#ccf"), H("#669"), 1, 1))
    pg = poly([(10, 10), (20, 10), (22, 12), (22, 23), (10, 23)])
    ic.solid(pg, WHITE, WHITE, H("#ccc"), LINE)
    for y in (13, 16, 19):
        ic.put(rect(12, y, 19, y), H("#888"))
    pencil = poly([(25, 5), (28, 8), (17, 19), (13, 21), (15, 17)])
    ic.solid(pencil, YELLOW, H("#ff9"), H("#c90"), LINE)
    ic.put(poly([(13, 21), (15, 17), (17, 19)]), H("#fc9"))
    ic.px(13, 20, LINE)
    ic.put(poly([(25, 5), (28, 8), (26.5, 9.5), (23.5, 6.5)]), H("#f69"))
    return ic


def floppy(label=True):
    ic = Icon()
    body = poly([(2, 2), (27, 2), (30, 5), (30, 30), (2, 30)])
    ic.solid(body, H("#444"), H("#777"), H("#222"), BLACK)
    sh = rect(9, 2, 23, 12)
    ic.solid(sh, H("#bbb"), H("#eee"), H("#888"), H("#333"),
             grad=(H("#eee"), H("#999"), 1, 0.4))
    ic.put(rect(18, 4, 20, 10), H("#333"))
    if label:
        lb = rect(6, 16, 26, 30)
        ic.solid(lb, WHITE, WHITE, H("#ccc"), H("#333"))
        ic.put(rect(7, 16, 25, 17), H("#36c"))
        ic.put(rect(9, 21, 23, 21), H("#888"))
        ic.put(rect(9, 24, 20, 24), H("#888"))
        ic.put(rect(9, 27, 22, 27), H("#888"))
    ic.px(4, 4, H("#888"))
    ic.px(28, 28, H("#111"))
    return ic


def baddisk():
    ic = floppy(label=False)
    lb = rect(6, 16, 26, 30)
    ic.solid(lb, WHITE, WHITE, H("#ccc"), H("#333"))
    q = (rect(14, 18, 17, 18) | {(13, 19), (18, 19), (18, 20), (17, 21), (16, 22)} |
         rect(15, 23, 15, 25) | rect(15, 27, 15, 28))
    q = q | {(x + 1, y) for (x, y) in q}
    ic.put(q, RED)
    return ic


def harddisk():
    ic = Icon()
    top = poly([(4, 9), (28, 9), (31, 12), (7, 12)])
    front = rect(1, 12, 27, 24)
    side = poly([(28, 12), (31, 12), (31, 21), (28, 24)])
    ic.solid(front, H("#ccc"), H("#eee"), H("#999"), LINE,
             grad=(H("#eee"), H("#bbb"), 0, 1))
    ic.put(top, H("#eee"))
    ic.outline(top)
    ic.put(side, H("#999"))
    ic.outline(side)
    ic.put(line(1, 12, 4, 9), LINE)
    ic.put(rect(4, 15, 20, 15), H("#888"))
    ic.put(rect(4, 16, 20, 16), WHITE)
    ic.put(rect(4, 19, 14, 19), H("#888"))
    ic.put(rect(22, 19, 24, 20), H("#0c0"))
    ic.px(22, 19, H("#9f9"))
    ic.put(rect(2, 24, 27, 25), H("#555"))
    ic.put(rect(3, 26, 26, 26), H("#888"))
    return ic


def ramdisk():
    ic = Icon()
    for y in range(9, 24, 3):
        ic.put(rect(2, y, 7, y + 1), H("#ccc"))
        ic.put(rect(2, y + 1, 7, y + 1), H("#888"))
        ic.put(rect(24, y, 29, y + 1), H("#ccc"))
        ic.put(rect(24, y + 1, 29, y + 1), H("#888"))
    ic.solid(rect(6, 6, 25, 25), H("#333"), H("#666"), H("#111"), BLACK)
    ic.solid(rect(10, 10, 21, 21), H("#3c6"), H("#9f9"), H("#063"), H("#030"))
    ic.put(rect(13, 13, 18, 18), H("#063"))
    ic.put(rect(14, 14, 17, 17), H("#ff3"))
    ic.px(8, 8, H("#999"))
    return ic


def trash(full=False):
    ic = Icon()
    can = poly([(6, 9), (26, 9), (25, 30), (7, 30)])
    ic.solid(can, H("#bbb"), H("#eee"), H("#777"), LINE)
    # its body round: lit left of middle, dark at the right
    inner = can - edge(can)
    xs = [x for (x, _) in inner]
    lo, hi = min(xs), max(xs)
    for (x, y) in inner:
        t = (x - lo) / (hi - lo)
        c = mix(H("#ddd"), WHITE, t / 0.35) if t < 0.35 else mix(WHITE, H("#777"), (t - 0.35) / 0.65)
        ic.px(x, y, c)
    for gx in (11, 16, 21):
        ic.put(rect(gx, 12, gx, 27), H("#666"))
        ic.put(rect(gx + 1, 12, gx + 1, 27), WHITE if gx < 18 else H("#bbb"))
    ic.put(rect(7, 28, 25, 28), H("#888"))
    if full:
        # papers up from it, the lid tipped on its side
        ic.solid(poly([(9, 3), (16, 1), (18, 8), (10, 9)]), WHITE, WHITE, H("#ccc"), LINE)
        ic.solid(poly([(15, 4), (23, 2), (24, 9), (16, 9)]), H("#ffc"), WHITE, H("#cc9"), LINE)
        ic.put(rect(12, 4, 14, 4), H("#36c"))
        lid = poly([(3, 7), (24, 4), (25, 7), (4, 10)])
        ic.solid(lid, H("#ccc"), H("#eee"), H("#888"), LINE)
        ic.put(poly([(12, 3), (16, 2.4), (16.4, 4), (12.4, 4.6)]), H("#999"))
        ic.outline(poly([(12, 3), (16, 2.4), (16.4, 4), (12.4, 4.6)]))
    else:
        lid = rect(4, 6, 28, 9)
        ic.solid(lid, H("#ccc"), H("#eee"), H("#888"), LINE)
        handle = rect(13, 3, 19, 6) - rect(15, 5, 17, 6)
        ic.solid(handle, H("#bbb"), H("#eee"), H("#777"), LINE)
    return ic


def package(ic=None):
    ic = ic or Icon()
    front = poly([(2, 12), (23, 12), (23, 31), (2, 31)])
    top = poly([(2, 12), (9, 4), (31, 4), (23, 12)])
    side = poly([(23, 12), (31, 4), (31, 23), (23, 31)])
    ic.solid(front, H("#c96"), H("#fc9"), H("#963"), H("#330"))
    ic.put(top, H("#fc9"))
    ic.outline(top, H("#330"))
    ic.put(side - edge(side), H("#963"))
    ic.outline(side, H("#330"))
    tape = poly([(11, 13), (15, 13), (15, 30), (11, 30)])
    ic.put(tape, H("#ffc"))
    ic.put(poly([(12.5, 12), (18, 5), (22, 5), (16.5, 12)]), H("#ffc"))
    ic.put(rect(11, 13, 11, 30), H("#cc9"))
    return ic


# -- the programs --

def window(ic, x0, y0, x1, y1, content=WHITE, bar=True):
    """a Platinum window: a beveled frame, a striped title bar"""
    ic.solid(rect(x0, y0, x1, y1), GRAY_F, WHITE, GRAY_D, LINE)
    if bar:
        for y in range(y0 + 2, y0 + 5):
            ic.put(rect(x0 + 2, y, x1 - 2, y), GRAY_D if (y - y0) % 2 == 0 else WHITE)
        ic.solid(rect(x0 + 2, y0 + 1, x0 + 5, y0 + 5), GRAY_F, WHITE, GRAY_D, LINE)
        top = y0 + 6
    else:
        top = y0 + 2
    ic.put(rect(x0 + 2, top, x1 - 2, y1 - 2), content)
    ic.put(rect(x0 + 2, top, x1 - 2, top), GRAY_D)
    ic.put(rect(x0 + 2, top, x0 + 2, y1 - 2), GRAY_D)
    return top + 1


def generic():
    ic = Icon()
    t = window(ic, 1, 4, 30, 27)
    ic.put(rect(5, t + 2, 20, t + 2), H("#36c"))
    for i, y in enumerate(range(t + 5, 25, 3)):
        ic.put(rect(5, y, 25 - 4 * (i % 2), y), H("#999"))
    return ic


def terminal():
    ic = Icon()
    t = window(ic, 1, 4, 30, 27, content=H("#111"))
    g = H("#3f3")
    ic.put({(5, t + 3), (6, t + 4), (7, t + 5), (6, t + 6), (5, t + 7)}, g)
    ic.put(rect(9, t + 7, 13, t + 7), g)
    ic.put(rect(5, t + 10, 18, t + 10), H("#393"))
    return ic


def frogsurf():
    ic = Icon()
    globe = ellipse(13, 18, 12.5)
    ic.solid(globe, H("#36c"), H("#69f"), H("#036"), H("#003"),
             grad=(H("#69f"), H("#036"), 1, 1))
    land = (ellipse(9, 13, 5, 4) | ellipse(15, 24, 5, 3.5) | ellipse(5, 21, 3, 3)) & (globe - edge(globe))
    ic.put(land, H("#393"))
    ic.put({(x, y) for (x, y) in land if (x - 1, y - 1) not in land}, H("#6c6"))
    # the frog, up over its top right
    body = ellipse(24, 14, 7, 6)
    ic.solid(body, H("#3c3"), H("#9f6"), H("#060"), H("#030"))
    for ex in (20.5, 27.5):
        e = ellipse(ex, 5.5, 3.5)
        ic.solid(e, WHITE, WHITE, H("#ccc"), H("#030"))
        ic.put(rect(int(ex), 5, int(ex) + 1, 6), BLACK)
    ic.put(rect(21, 16, 28, 16), H("#030"))
    ic.put(rect(19, 9, 29, 10) & body, H("#3c3"))
    return ic


def nugedit():
    ic = page()
    for y in (11, 14, 17, 20, 23):
        ic.put(rect(9, y, 18 if y > 19 else 22, y), H("#555"))
    pencil = poly([(28, 11), (31, 14), (20, 26), (16, 28), (18, 23)])
    ic.solid(pencil, YELLOW, H("#ff9"), H("#c90"), LINE)
    ic.put(poly([(16, 28), (18, 23), (20, 25)]), H("#fc9"))
    ic.px(16, 27, LINE)
    ic.put(poly([(28, 11), (31, 14), (30, 15.5), (26.5, 12.5)]), H("#f69"))
    return ic


def nugmon():
    ic = Icon()
    t = window(ic, 1, 3, 30, 28, content=H("#012"))
    import random
    rnd = random.Random(7)
    for x in range(4, 28):
        h = int(3 + 9 * abs(math.sin(x * 0.55)) + rnd.random() * 3)
        ic.put(rect(x, 24 - h, x, 24), H("#0c3") if x % 2 else H("#3f6"))
        ic.px(x, 24 - h, H("#cfc"))
    ic.put(rect(3, 25, 28, 26), H("#333"))
    text(ic, 4, 22, "CPU", H("#ff3"))
    ic.put(rect(4, 21, 14, 21), H("#012"))
    return ic


def eyes():
    ic = Icon()
    for cx, px in ((8.5, 10), (23.5, 25)):
        e = ellipse(cx, 16, 7.5, 13)
        ic.solid(e, WHITE, WHITE, H("#ccc"), LINE)
        ic.put(ellipse(px + 0.5, 18, 3.5, 4.5), H("#39c"))
        ic.put(ellipse(px + 0.5, 18, 2, 2.6), BLACK)
        ic.px(px - 1, 16, WHITE)
    return ic


def calculator():
    ic = Icon()
    ic.solid(rect(5, 1, 26, 30), H("#ccc"), H("#eee"), H("#888"), LINE)
    ic.solid(rect(8, 4, 23, 9), H("#9c9"), H("#696"), H("#cfc"), H("#333"))
    text(ic, 19, 5, "0", H("#030"))
    cols = [H("#eee")] * 3 + [H("#f93")]
    for r in range(4):
        for c in range(4):
            k = rect(8 + c * 4, 12 + r * 4, 10 + c * 4, 14 + r * 4)
            col = cols[c] if r < 3 else (H("#69c") if c < 3 else H("#f93"))
            ic.solid(k, col, WHITE, darker(col, 0.3), H("#333"))
    return ic


def landmine():
    ic = Icon()
    for a in range(8):
        t = a * math.pi / 4
        ic.put(line(16, 16, round(16 + 14 * math.cos(t)), round(16 + 14 * math.sin(t)), 2), H("#444"))
    ball = ellipse(16, 16, 9.5)
    ic.solid(ball, H("#333"), H("#666"), H("#111"), BLACK,
             grad=(H("#666"), H("#111"), 1, 1))
    ic.put(ellipse(13, 13, 2.5), H("#ccc"))
    ic.px(12, 12, WHITE)
    ic.put(rect(15, 4, 17, 6), H("#c00"))
    return ic


def doubles():
    ic = Icon()
    ic.solid(rect(1, 1, 30, 30), H("#bba"), H("#ddc"), H("#887"), LINE)
    cols = {2: H("#eee"), 4: H("#ffc"), 8: H("#f96"), 1: H("#fc6")}
    grid = [[2, 0, 0, 4], [0, 1, 0, 0], [0, 0, 8, 0], [1, 0, 0, 2]]
    for r in range(4):
        for c in range(4):
            v = grid[r][c]
            k = rect(3 + c * 7, 3 + r * 7, 8 + c * 7, 8 + r * 7)
            col = cols[v] if v else H("#cc9")
            ic.solid(k, col, lighter(col, 0.5), darker(col, 0.2), H("#776") if not v else H("#553"))
            if v:
                text(ic, 4 + c * 7, 4 + r * 7, str(v), H("#333") if v != 8 else WHITE)
    return ic


def floppysaver():
    ic = floppy()
    band = poly([(4, 24), (22, 4), (28, 9), (10, 29)])
    ic.solid(band, H("#fc9"), H("#ffc"), H("#c96"), H("#630"))
    pad = poly([(11, 16), (16, 10.5), (21, 15.5), (16, 21)])
    ic.solid(pad, H("#fff"), WHITE, H("#ddd"), H("#c96"))
    for (x, y) in ((8, 22), (10, 20), (22, 9), (24, 11), (7, 25), (25, 8)):
        ic.px(x, y, H("#c96"))
    return ic


def network():
    ic = Icon()

    def mon(x, y):
        ic.solid(rect(x, y, x + 11, y + 10), GRAY_F, WHITE, GRAY_D, LINE)
        ic.solid(rect(x + 2, y + 2, x + 9, y + 7), SCREEN, H("#69f"), H("#036"), H("#036"))
        ic.put(rect(x + 3, y + 11, x + 8, y + 12), GRAY_M)
        ic.outline(rect(x + 2, y + 11, x + 9, y + 13))
    mon(2, 2)
    mon(18, 2)
    c = H("#fc0")
    ic.put(rect(7, 15, 7, 20) | rect(23, 15, 23, 20) | rect(7, 20, 23, 20) | rect(15, 20, 15, 26), c)
    ic.put(rect(7, 21, 23, 21) | rect(16, 21, 16, 26), H("#960"))
    ic.solid(rect(11, 24, 20, 29), H("#999"), H("#ccc"), H("#555"), LINE)
    ic.put(rect(13, 26, 14, 27), GREEN)
    ic.put(rect(17, 26, 18, 27), GREEN)
    return ic


def settings():
    ic = Icon()
    ic.solid(rect(2, 2, 29, 29), GRAY_F, WHITE, GRAY_D, LINE)
    for i, (x, k, col) in enumerate(((8, 10, H("#c33")), (16, 20, H("#3c3")), (24, 13, H("#36f")))):
        ic.put(rect(x, 5, x, 26), H("#555"))
        ic.put(rect(x + 1, 5, x + 1, 26), WHITE)
        ic.solid(rect(x - 3, k - 2, x + 3, k + 2), col, lighter(col, 0.5), darker(col, 0.35), LINE)
        ic.put(rect(x - 2, k, x + 2, k), darker(col, 0.5))
    return ic


def about():
    """a compact Mac: platinum case, blue screen, a Nugget on it"""
    ic = Icon()
    case = rect(6, 1, 25, 28)
    ic.solid(case, H("#ddc"), WHITE, H("#998"), LINE, grad=(WHITE, H("#cca"), 0.6, 1))
    ic.solid(rect(9, 4, 22, 15), SCREEN, H("#036"), H("#69f"), H("#333"))
    ic.put(rect(13, 7, 17, 11), H("#fc3"))
    ic.put(rect(14, 8, 16, 10), H("#c90"))
    ic.put(rect(11, 21, 13, 21), H("#998"))
    ic.put(rect(16, 21, 22, 22), H("#333"))
    ic.put(rect(16, 23, 22, 23), H("#998"))
    ic.solid(rect(7, 28, 24, 30), H("#bba"), H("#ddc"), H("#887"), LINE)
    return ic


def nuggetinstall():
    ic = floppy()
    ar = poly([(14, 0), (18, 0), (18, 8), (23, 8), (16, 16), (9, 8), (14, 8)])
    ic.solid(ar, H("#3c3"), H("#9f9"), H("#060"), H("#030"))
    return ic


def wallpaper():
    ic = Icon()
    ic.solid(rect(1, 3, 30, 28), H("#c93"), H("#fc6"), H("#630"), H("#330"))
    ic.put(rect(3, 5, 28, 26), H("#963"))
    pic = rect(5, 7, 26, 24)
    ic.grad(pic, H("#9cf"), H("#ccf"), 0, 1)
    ic.put(ellipse(21, 11, 2.5), H("#ff6"))
    ic.put(poly([(5, 24), (12, 14), (19, 24)]), H("#696"))
    ic.put(poly([(11, 24), (19, 16), (27, 24)]), H("#363"))
    ic.put(poly([(12, 14), (13.5, 16), (10.5, 16)]), WHITE)
    ic.outline(pic, H("#330"))
    return ic


def paint():
    ic = Icon()
    pic = rect(1, 4, 25, 26)
    ic.solid(pic, WHITE, WHITE, H("#ccc"), LINE)
    ic.put(poly([(2, 25), (10, 13), (18, 25)]), H("#39f"))
    ic.put(ellipse(17, 10, 3), H("#f33"))
    ic.put(rect(13, 18, 23, 20), H("#fc0"))
    brush = poly([(31, 13), (31, 16), (19, 28), (17, 26)])
    ic.solid(brush, H("#c96"), H("#fc9"), H("#963"), LINE)
    ic.put(poly([(14, 29), (17, 26), (19, 28), (16, 31)]), H("#ccc"))
    ic.put(poly([(11, 31), (14, 28), (17, 31)]), H("#f33"))
    return ic


def solitaire():
    ic = Icon()
    back = poly([(2, 6), (14, 2), (20, 23), (8, 27)])
    ic.solid(back, H("#36c"), H("#69f"), H("#036"), LINE)
    inner = back - grow(edge(back))
    ic.put({(x, y) for (x, y) in inner if (x + y) % 3 == 0}, H("#9cf"))
    card = rect(12, 6, 29, 30)
    ic.solid(card, WHITE, WHITE, H("#ccc"), LINE)
    heart = ellipse(18, 15, 2.8) | ellipse(23, 15, 2.8) | poly([(15.3, 16), (25.7, 16), (20.5, 24)])
    ic.put(heart, H("#c00"))
    ic.px(17, 14, H("#f66"))
    text(ic, 14, 8, "A", H("#c00"))
    return ic


def bricks():
    ic = Icon()
    ic.solid(rect(1, 1, 30, 30), H("#036"), H("#369"), H("#003"), LINE)
    cols = [H("#f33"), H("#f93"), H("#ff3"), H("#3c3"), H("#39f")]
    for r, col in enumerate(cols):
        for c in range(4):
            x = 3 + c * 7 - (3 if r % 2 else 0)
            k = rect(max(3, x), 4 + r * 3, min(28, x + 5), 5 + r * 3)
            ic.put(k, col)
            ic.put({(x2, 4 + r * 3) for (x2, _) in k}, lighter(col, 0.5))
    ic.put(ellipse(18, 22, 1.6), WHITE)
    ic.solid(rect(9, 26, 20, 28), H("#ccc"), WHITE, H("#888"), H("#ccc"))
    return ic


def facets():
    ic = Icon()
    top = poly([(5, 10), (10, 4), (22, 4), (27, 10)])
    bot = poly([(5, 10), (27, 10), (16, 28)])
    ic.put(top, H("#9ff"))
    ic.put(bot, H("#39c"))
    for (a, b, c, col) in (((10, 4), (16, 10), (5, 10), H("#cff")),
                           ((16, 10), (22, 4), (27, 10), H("#6cf")),
                           ((5, 10), (12, 10), (16, 28), H("#6cf")),
                           ((20, 10), (27, 10), (16, 28), H("#069"))):
        ic.put(poly([a, b, c]), col)
    ic.put(poly([(12, 10), (20, 10), (16, 28)]), H("#39c"))
    ic.outline(top | bot, H("#036"))
    ic.put(line(5, 10, 27, 10), H("#036"))
    ic.px(12, 6, WHITE)
    ic.px(13, 6, WHITE)
    ic.px(12, 7, WHITE)
    return ic


def lisaquest():
    ic = Icon()
    stone, sl, sd = H("#999"), H("#ccc"), H("#666")
    tower = rect(10, 10, 21, 28)
    ic.solid(tower, stone, sl, sd, LINE)
    for x in (10, 14, 18):
        ic.solid(rect(x, 6, x + 3, 10), stone, sl, sd, LINE)
    for y in range(13, 28, 3):
        ic.put(rect(11, y, 20, y), H("#777"))
    ic.solid(rect(14, 20, 17, 28), H("#630"), H("#963"), H("#310"), LINE)
    ic.put(rect(15, 14, 16, 16), BLACK)
    ic.put(rect(15, 0, 15, 6), H("#333"))
    ic.put(poly([(16, 0), (21, 1.5), (16, 3)]), H("#c00"))
    ic.put(rect(2, 28, 29, 30), H("#393"))
    ic.put(rect(2, 28, 29, 28), H("#6c6"))
    return ic


def bubbles():
    ic = Icon()
    for (cx, cy, col) in ((7, 6, H("#f33")), (16, 6, H("#3c3")), (25, 6, H("#39f")),
                          (11.5, 13.5, H("#fc0")), (20.5, 13.5, H("#c3f"))):
        b = ellipse(cx, cy, 4.5)
        ic.solid(b, col, lighter(col, 0.5), darker(col, 0.4), darker(col, 0.7),
                 grad=(lighter(col, 0.3), darker(col, 0.2), 1, 1))
        ic.px(int(cx) - 2, int(cy) - 2, WHITE)
    ar = poly([(16, 18), (20, 23), (17.5, 23), (17.5, 31), (14.5, 31), (14.5, 23), (12, 23)])
    ic.solid(ar, H("#ccc"), WHITE, H("#888"), LINE)
    return ic


def chuckapuck():
    ic = Icon()
    table = poly([(9, 3), (23, 3), (31, 30), (1, 30)])
    ic.solid(table, H("#c96"), H("#fc9"), H("#963"), H("#330"),
             grad=(H("#fc9"), H("#c96"), 0, 1))
    ic.put(line(6, 13, 26, 13), H("#c33"))
    ic.put(rect(16, 7, 19, 9), H("#36c"))
    ic.put(rect(1, 30, 31, 31), H("#630"))
    puck = ellipse(12, 22, 5, 3)
    ic.solid(puck, H("#c00"), H("#f66"), H("#600"), BLACK)
    ic.px(10, 21, WHITE)
    return ic


def nugirc():
    ic = Icon()
    a = rect(1, 2, 19, 13) | poly([(3, 13), (8, 13), (3, 18)])
    ic.solid(a, H("#69f"), H("#9cf"), H("#36c"), H("#036"))
    for y in (5, 8):
        ic.put(rect(4, y, 14 if y == 8 else 16, y), WHITE)
    b = rect(11, 12, 30, 25) | poly([(23, 25), (29, 25), (29, 30)])
    ic.solid(b, H("#ffc"), WHITE, H("#cc9"), H("#663"))
    for y in (15, 18, 21):
        ic.put(rect(14, y, 26 if y < 21 else 21, y), H("#663"))
    return ic


def nugmud():
    ic = Icon()
    # a dungeon's door, a torch either side
    wall = rect(1, 2, 30, 30)
    ic.solid(wall, H("#666"), H("#999"), H("#333"), LINE)
    for y in range(5, 30, 4):
        off = 0 if (y // 4) % 2 else 3
        ic.put(rect(2, y, 29, y), H("#444"))
        for x in range(2 + off, 30, 6):
            ic.put(rect(x, y - 3, x, y - 1), H("#444"))
    door = rect(10, 9, 21, 30) | ellipse(15.9, 10, 6, 5)
    door = {(x, y) for (x, y) in door if 10 <= x <= 21}
    ic.solid(door, H("#963"), H("#c96"), H("#630"), H("#210"))
    for x in (13, 16, 19):
        ic.put(rect(x, 8, x, 29) & door, H("#630"))
    ic.put(rect(18, 19, 19, 20), H("#fc3"))
    for tx in (5, 26):
        ic.put(rect(tx, 15, tx + 1, 21), H("#630"))
        ic.put(ellipse(tx + 1, 12.5, 2, 3), H("#f90"))
        ic.put(ellipse(tx + 1, 13.5, 1, 1.6), H("#ff6"))
    return ic


def actionguy():
    """Super Action Guy: a hero mid-jump, cape out"""
    ic = Icon()
    cape = poly([(12, 11), (19, 11), (26, 26), (18, 22), (10, 27)])
    ic.solid(cape, H("#c00"), H("#f33"), H("#600"), H("#300"))
    head = ellipse(15.5, 7, 4.5)
    ic.solid(head, H("#fc9"), H("#ffc"), H("#c96"), H("#630"))
    ic.put(rect(11, 2, 20, 4) & head, H("#630"))
    ic.put(rect(13, 7, 14, 7) | rect(17, 7, 18, 7), BLACK)
    body = rect(12, 11, 19, 21)
    ic.solid(body, H("#36f"), H("#69f"), H("#039"), H("#003"))
    ic.put(rect(12, 18, 19, 19), H("#fc0"))
    ic.solid(poly([(5, 9), (8, 7), (13, 12), (12, 15)]), H("#36f"), H("#69f"), H("#039"), H("#003"))
    ic.solid(ellipse(5.5, 7.5, 2), H("#fc9"), H("#ffc"), H("#c96"), H("#630"))
    ic.solid(poly([(19, 12), (24, 15), (23, 17), (18, 15)]), H("#36f"), H("#69f"), H("#039"), H("#003"))
    ic.solid(rect(12, 22, 14, 29), H("#039"), H("#36f"), H("#003"), H("#003"))
    ic.solid(rect(17, 22, 19, 27), H("#039"), H("#36f"), H("#003"), H("#003"))
    ic.put(rect(11, 28, 15, 30), H("#c00"))
    ic.put(rect(17, 26, 21, 28), H("#c00"))
    return ic


def timeguy():
    """Time Guy 3D: a corridor in perspective, a door of light at its end"""
    ic = Icon()
    ic.put(rect(0, 2, 31, 29), H("#333"))
    ic.put(poly([(0, 2), (31, 2), (20, 10), (11, 10)]), H("#669"))          # ceiling
    ic.put(poly([(0, 29), (31, 29), (20, 20), (11, 20)]), H("#963"))        # floor
    ic.put(poly([(0, 2), (11, 10), (11, 20), (0, 29)]), H("#99c"))          # left wall
    ic.put(poly([(31, 2), (20, 10), (20, 20), (31, 29)]), H("#669"))        # right wall
    ic.put(rect(11, 10, 20, 20), H("#003"))
    ic.put(rect(13, 12, 18, 20), H("#ff9"))
    ic.put(rect(14, 13, 17, 20), WHITE)
    for k in range(4):
        y = 29 - k * 3
        x0 = round(0 + 11 * (29 - y) / 9)
        ic.put(line(x0, y, 31 - x0, y), H("#c96"))
    ic.outline(rect(0, 2, 31, 29))
    ic.put(rect(15, 15, 16, 16) | rect(14, 17, 17, 19), H("#c00"))
    return ic


def moof():
    """Legend of Moof: a hero's face, his pointed hat"""
    ic = Icon()
    hat = poly([(16, 0), (27, 11), (5, 11)])
    ic.solid(hat, H("#393"), H("#6c6"), H("#063"), H("#030"))
    ic.put(rect(3, 10, 28, 12), H("#063"))
    ic.outline(rect(3, 10, 28, 12), H("#030"))
    face = ellipse(16, 18, 9, 8)
    ic.solid(face, H("#fc9"), H("#ffc"), H("#c96"), H("#630"))
    ic.put(rect(11, 16, 12, 18) | rect(19, 16, 20, 18), BLACK)
    ic.px(11, 16, WHITE)
    ic.px(19, 16, WHITE)
    ic.put(rect(14, 22, 17, 22), H("#c66"))
    ic.put(poly([(6, 14), (2, 20), (7, 19)]) | poly([(26, 14), (30, 20), (25, 19)]), H("#fc9"))
    ic.outline(poly([(6, 14), (2, 20), (7, 19)]) | poly([(26, 14), (30, 20), (25, 19)]), H("#630"))
    tunic = poly([(7, 31), (10, 26), (22, 26), (25, 31)])
    ic.solid(tunic, H("#393"), H("#6c6"), H("#063"), H("#030"))
    ic.put(rect(15, 26, 16, 31), H("#963"))
    return ic


def borrowcar():
    """Great Borrow Car 6: a red car seen from above, at an angle"""
    ic = Icon()
    a = math.radians(-40)
    ca, sa = math.cos(a), math.sin(a)

    def P(x, y):
        return (16 + x * ca - y * sa, 16 + x * sa + y * ca)

    for (wx, wy) in ((-9, -7), (9, -7), (-9, 7), (9, 7)):
        ic.put(poly([P(wx - 2.5, wy - 2), P(wx + 2.5, wy - 2), P(wx + 2.5, wy + 2), P(wx - 2.5, wy + 2)]), H("#111"))
    body = poly([P(-14, -6), P(14, -6), P(15, 0), P(14, 6), P(-14, 6), P(-15, 0)])
    ic.solid(body, H("#c00"), H("#f33"), H("#600"), H("#300"))
    glass = poly([P(-6, -5), P(5, -5), P(8, 0), P(5, 5), P(-6, 5), P(-8, 0)])
    ic.solid(glass, H("#9cf"), H("#cff"), H("#369"), H("#033"))
    roof = poly([P(-4, -4), P(3, -4), P(4, 0), P(3, 4), P(-4, 4), P(-5, 0)])
    ic.solid(roof, H("#c00"), H("#f33"), H("#900"), H("#600"))
    for (x, y) in (P(14, -4), P(14, 4)):
        ic.put(ellipse(x, y, 1.2), H("#ff9"))
    return ic


def doom():
    """DOOM: the 1-bit icon's letters, in fire's colors on dark"""
    ic = Icon()
    b = WM["DOOM"]
    plate = rect(0, 7, 31, 23)
    ic.solid(plate, H("#333"), H("#555"), H("#111"), BLACK)
    for y in range(N):
        for x in range(N):
            if (x, y) in plate and 9 < y < 21 and 2 < x < 29 and not b[y][x]:
                t = (y - 10) / 10
                ic.px(x, y, mix(H("#ff6"), H("#c00"), t) if t < 0.7 else mix(H("#c00"), H("#600"), (t - 0.7) / 0.3))
    for y in range(10, 21):
        for x in range(3, 29):
            if b[y][x] and ic.p[y][x] is not None and any(
                    (0 <= x + dx < N and not b[y][x + dx]) for dx in (-1, 1)):
                ic.px(x, y, H("#300"))
    return ic


def gbemu():
    """GB Emu: a handheld, a green screen"""
    ic = Icon()
    case = rect(6, 1, 25, 30)
    ic.solid(case, H("#ccc"), H("#eee"), H("#888"), LINE)
    ic.solid(rect(8, 3, 23, 15), H("#669"), H("#336"), H("#99c"), H("#333"))
    ic.put(rect(10, 5, 21, 13), H("#9c6"))
    ic.put(poly([(10, 13), (14, 8), (18, 13)]), H("#363"))
    ic.put(rect(18, 6, 19, 7), H("#363"))
    ic.put(rect(9, 20, 13, 21) | rect(10, 19, 12, 22) - {(9, 20)} | rect(11, 18, 11, 23), H("#333"))
    ic.put(rect(9, 20, 13, 20) | rect(11, 18, 11, 22), H("#333"))
    for (x, y) in ((19, 21), (22, 19)):
        ic.put(ellipse(x, y, 1.7), H("#c06"))
        ic.px(x - 1, y - 1, H("#f69"))
    ic.put(rect(13, 26, 14, 26) | rect(17, 26, 18, 26), H("#888"))
    for x in (20, 22):
        ic.put(line(x, 29, x + 3, 26), H("#999"))
    return ic


def dillo():
    """Dillo, the web: a globe lit from the top left"""
    ic = Icon()
    g = ellipse(16, 16, 14.5)
    ic.solid(g, H("#39f"), H("#9cf"), H("#036"), H("#003"),
             grad=(H("#9cf"), H("#036"), 1, 1))
    inner = g - edge(g)
    land = (ellipse(11, 11, 6, 4) | ellipse(20, 21, 6, 5) | ellipse(24, 9, 3, 3)) & inner
    ic.put(land, H("#393"))
    ic.put({(x, y) for (x, y) in land if (x - 1, y - 1) not in land}, H("#6c6"))
    for y in (9, 16, 23):
        ic.put({(x, yy) for (x, yy) in inner if yy == y and (x + y) % 2}, H("#cff"))
    ic.put({(x, y) for (x, y) in inner if x == 16 and y % 2}, H("#cff"))
    return ic


def nugmail():
    ic = Icon()
    env = rect(1, 7, 30, 26)
    ic.solid(env, WHITE, WHITE, H("#ccc"), LINE)
    ic.put(line(1, 7, 15, 18) | line(30, 7, 16, 18), H("#888"))
    ic.put(line(1, 26, 12, 16) | line(30, 26, 19, 16), H("#bbb"))
    st = rect(23, 9, 28, 14)
    ic.solid(st, H("#c00"), H("#f66"), H("#900"), H("#600"))
    ic.put(rect(25, 11, 26, 12), WHITE)
    ic.put(rect(1, 7, 30, 7), LINE)
    return ic


def nugftp():
    ic = Icon()
    for y0, col in ((2, H("#69f")), (24, H("#fc3"))):
        b = rect(3, y0, 28, y0 + 5)
        ic.solid(b, col, lighter(col, 0.5), darker(col, 0.35), LINE)
        ic.put(rect(5, y0 + 2, 9, y0 + 3), darker(col, 0.5))
    up = poly([(11, 9), (16, 14), (13, 14), (13, 21), (9, 21), (9, 14), (6, 14)])
    dn = poly([(21, 21), (26, 16), (23, 16), (23, 9), (19, 9), (19, 16), (16, 16)])
    ic.solid(up, H("#3c3"), H("#9f9"), H("#060"), H("#030"))
    ic.solid(dn, H("#c33"), H("#f99"), H("#600"), H("#300"))
    return ic


def visuallua():
    ic = Icon()
    t = window(ic, 1, 1, 25, 24)
    ic.solid(rect(5, t + 2, 21, t + 5), H("#eee"), WHITE, H("#999"), H("#555"))
    ic.solid(rect(5, t + 8, 12, t + 11), H("#ddd"), WHITE, H("#888"), LINE)
    moon = ellipse(23.5, 23.5, 7.5)
    ic.solid(moon, H("#009"), H("#33c"), H("#003"), H("#003"))
    ic.put(ellipse(26, 21, 2.2), WHITE)
    ic.put(ellipse(30.5, 15.5, 1.8), H("#009"))
    return ic


def packages_app():
    ic = package()
    ar = poly([(14, 0), (19, 0), (19, 6), (23, 6), (16.5, 13), (10, 6), (14, 6)])
    ic.solid(ar, H("#3c3"), H("#9f9"), H("#060"), H("#030"))
    return ic


def classicube():
    """ClassiCube: a block of grass and earth"""
    ic = Icon()
    top = poly([(16, 2), (30, 9), (16, 16), (2, 9)])
    left = poly([(2, 9), (16, 16), (16, 31), (2, 24)])
    right = poly([(16, 16), (30, 9), (30, 24), (16, 31)])
    ic.put(top, H("#6c3"))
    ic.put(left, H("#963"))
    ic.put(right, H("#630"))
    import random
    rnd = random.Random(3)
    for (x, y) in sorted(top):
        if rnd.random() < 0.25:
            ic.px(x, y, H("#9f6") if rnd.random() < 0.5 else H("#393"))
    for s, base in ((left, H("#963")), (right, H("#630"))):
        for (x, y) in sorted(s):
            if rnd.random() < 0.2:
                ic.px(x, y, lighter(base, 0.25) if rnd.random() < 0.5 else darker(base, 0.3))
    # the grass down over the sides' tops
    for (x, y) in left | right:
        d = y - (9 + (x - 2) / 2 if x <= 16 else 16 - (x - 16) / 2)
        if d < 3 or (d < 5 and (x * 7) % 3 == 0):
            ic.px(x, y, H("#393") if (x, y) in right else H("#6c3"))
    ic.outline(top | left | right, H("#220"))
    ic.put(line(16, 16, 16, 30), H("#220"))
    return ic


def nugwrite():
    """NugWrite: a page of paragraphs, a fountain pen"""
    ic = page()
    ic.put(rect(9, 11, 20, 12), H("#036"))
    for y in (16, 19, 22, 25, 28):
        ic.put(rect(9, y, 23 if y not in (22, 28) else 17, y), H("#777"))
    pen = poly([(29, 10), (31, 12), (21, 24), (18, 22)])
    ic.solid(pen, H("#036"), H("#36c"), H("#003"), BLACK)
    nib = poly([(18, 22), (21, 24), (16, 27)])
    ic.solid(nib, H("#fc3"), H("#ff9"), H("#960"), H("#630"))
    ic.put(rect(22, 17, 25, 17) & pen, H("#fc3"))
    return ic


BUILTIN = [  # nugdesk.c's I_ order
    ("FOLDER", folder), ("DOC", doc), ("TEXT", text_doc), ("APP", app),
    ("FLOPPY", floppy), ("BADDISK", baddisk), ("HD", harddisk), ("RAM", ramdisk),
    ("TRASH", trash), ("TRASHFULL", lambda: trash(True)), ("PKG", package),
]
PROGRAMS = {
    "GENERIC": generic, "TERMINAL": terminal, "FROGSURF": frogsurf, "NUGEDIT": nugedit,
    "NUGMON": nugmon, "EYES": eyes, "CALCULATOR": calculator, "LANDMINE": landmine,
    "DOUBLES": doubles, "FLOPPYSAVER": floppysaver, "FOLDER": folder, "NETWORK": network,
    "SETTINGS": settings, "ABOUT": about, "NUGGETINSTALL": nuggetinstall,
    "WALLPAPER": wallpaper, "PAINT": paint, "SOLITAIRE": solitaire, "BRICKS": bricks,
    "FACETS": facets, "LISAQUEST": lisaquest, "BUBBLES": bubbles, "CHUCKAPUCK": chuckapuck,
    "NUGIRC": nugirc, "NUGMUD": nugmud, "ACTIONGUY": actionguy, "TIMEGUY": timeguy,
    "MOOF": moof, "BORROWCAR": borrowcar, "DOOM": doom, "GBEMU": gbemu, "DILLO": dillo,
    "NUGMAIL": nugmail, "NUGFTP": nugftp, "VISUALLUA": visuallua, "PACKAGES": packages_app,
}
EXTRAS = [  # (the color desktop's alone: names as nugdesk's name_is has them)
    ("CLASSICUBE", classicube, ["classicube"]),
    ("NUGWRITE", nugwrite, ["nugwrite"]),
]


def read_png(path):
    """a 32x32 PNG (RGB or RGBA, 8 bits, not interlaced) as an Icon"""
    d = open(path, "rb").read()
    pos, idat, w = 8, b"", 0
    while pos < len(d):
        n, t = struct.unpack(">I4s", d[pos:pos + 8])
        c = d[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", c[:10])
            assert (w, h, depth) == (N, N, 8) and ctype in (2, 6), path
            bpp = 3 if ctype == 2 else 4
        elif t == b"IDAT":
            idat += c
        pos += 12 + n
    raw = zlib.decompress(idat)
    rows, prev, i = [], bytes(w * bpp), 0
    for y in range(N):
        f, line_ = raw[i], bytearray(raw[i + 1:i + 1 + w * bpp])
        i += 1 + w * bpp
        for x in range(len(line_)):
            a = line_[x - bpp] if x >= bpp else 0
            b, c = prev[x], prev[x - bpp] if x >= bpp else 0
            if f == 1: line_[x] = (line_[x] + a) & 255
            elif f == 2: line_[x] = (line_[x] + b) & 255
            elif f == 3: line_[x] = (line_[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line_[x] = (line_[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line_))
        prev = line_
    ic = Icon()
    for y in range(N):
        for x in range(N):
            px = rows[y][x * bpp:x * bpp + bpp]
            if bpp == 3 or px[3] >= 128:
                ic.p[y][x] = tuple(px[:3])
    return ic


def made():
    out = []
    for name, fn in BUILTIN:
        out.append(("I_" + name, fn))
    for name in WM_NAMES:
        out.append(("WMI_" + name, PROGRAMS[name]))
    for name, fn, _ in EXTRAS:
        out.append(("X_" + name, fn))
    icons = []
    for tag, fn in out:
        png = os.path.join(HERE, "..", "icons", tag.split("_", 1)[1].lower() + "-color.png")
        icons.append((tag, read_png(png) if os.path.exists(png) else fn()))
    return icons


def quant(ic):
    return [[None if c is None else near(c) for c in row] for row in ic.p]


def write_header(icons):
    out = ["/* the color desktop's icons (nugdesk.c, COLOR8): 32x32, a byte a pixel",
           " * in nugpal8.h's palette, a mask a row (bit 31 the left) -- made by",
           " * desktop/mkicons8.py (from icons/NAME-color.png, where there's one).",
           " * nugdesk's I_ icons, then wmicons.h's WMI_, then the extras. */",
           "#define ICON8_BUILTIN %d" % len(BUILTIN),
           "#define ICON8_PROGRAMS %d" % len(WM_NAMES),
           "#define ICON8_COUNT %d" % len(icons),
           "static const unsigned char icon8_px[ICON8_COUNT][1024] = {"]
    masks = []
    for tag, ic in icons:
        q = quant(ic)
        out.append("\t{\t/* %s */" % tag)
        flat = [0 if v is None else v for row in q for v in row]
        for i in range(0, 1024, 32):
            out.append("\t\t" + ",".join(str(v) for v in flat[i:i + 32]) + ",")
        out.append("\t},")
        masks.append([sum(1 << (31 - x) for x in range(N) if q[y][x] is not None) for y in range(N)])
    out.append("};")
    out.append("static const unsigned int icon8_mask[ICON8_COUNT][32] = {")
    for (tag, _), m in zip(icons, masks):
        out.append("\t{\t/* %s */" % tag)
        for i in range(0, 32, 8):
            out.append("\t\t" + ", ".join("0x%08x" % v for v in m[i:i + 8]) + ",")
        out.append("\t},")
    out.append("};")
    out.append("/* the extras' programs, by name (lower case) */")
    out.append("static const struct { const char *name; unsigned char icon; } icon8_names[] = {")
    for k, (name, _, names) in enumerate(EXTRAS):
        for nm in names:
            out.append('\t{ "%s", %d },' % (nm, len(BUILTIN) + len(WM_NAMES) + k))
    out.append("};")
    with open(os.path.join(HERE, "icons8.h"), "w") as f:
        f.write("\n".join(out) + "\n")


def sheet(icons, path):
    """4x: each icon on the desktop's gray, on white, and selected"""
    S, cols = 4, 8
    cw = 3 * (N + 4) * S
    rows = (len(icons) + cols - 1) // cols
    W, Hh = cols * cw, rows * (N + 8) * S
    img = [[(0x88, 0x88, 0x88)] * W for _ in range(Hh)]
    for k, (tag, ic) in enumerate(icons):
        q = quant(ic)
        ox, oy = (k % cols) * cw, (k // cols) * (N + 8) * S + 4 * S
        for v in range(3):
            bx = ox + v * (N + 4) * S
            for y in range(N):
                for x in range(N):
                    c = q[y][x]
                    if c is None:
                        col = (0x88, 0x88, 0x88) if v != 1 else WHITE
                    else:
                        col = PAL[c]
                        if v == 2:
                            col = PAL[near(tuple(int(ch * 0.55) for ch in col))]
                    for a in range(S):
                        row = img[oy + y * S + a]
                        for b in range(S):
                            row[bx + x * S + b] = col
            if v == 1:
                for y in range(-S, N * S + S):
                    for x in (-S, N * S + S - 1):
                        pass
    raw = b"".join(b"\0" + b"".join(bytes(c) for c in r) for r in img)

    def ch(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", W, Hh, 8, 2, 0, 0, 0))
                           + ch(b"IDAT", zlib.compress(raw)) + ch(b"IEND", b""))


def main():
    icons = made()
    if "--sheet" in sys.argv:
        sheet(icons, sys.argv[sys.argv.index("--sheet") + 1])
        print("\n".join("%d %s" % (k, t) for k, (t, _) in enumerate(icons)))
        return
    write_header(icons)


if __name__ == "__main__":
    main()
