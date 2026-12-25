#!/usr/bin/env python3
"""
The color desktop's photo title bars (nugdesk8, Appearance's Title bars):
photos of brushed metal in textures/ (stock photos, the user's, never in
the repository) made tiles of the caption's height, 19 rows by 512, in
the palette's grays -> desktop/metal8.h (git-ignored too):
  Aluminum (metal8, HAVE_METAL8): the first photo not named "brushed" --
    each row from a thin band at its place down the whole photo (its light
    across the bar, as Aqua's)
  Silver (silver8, HAVE_SILVER8): one named "brushed" (a subtler grain) --
    a piece from its middle, its lighting taken out (the grain less a wide
    blur of itself), the streaks drawn out along the row, about the face
Without a photo, no tile (no header without either): the desktop builds
without that choice.

    ./mktexture8.py
"""
import glob
import os

from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ROWS, W = 19, 512
# the palette's grays (userland/nugpal8.h): level -> index
GRAYS = [(0x77, 19), (0x88, 236), (0x99, 149), (0xAA, 7), (0xBB, 237), (0xCC, 192),
         (0xDD, 238), (0xEE, 239), (0xFF, 255)]


def quant(rows, carry):
    """each pixel the nearest gray, a little of its error carried along"""
    idx = []
    for row in rows:
        e, line = 0.0, []
        for v in row:
            v += e
            lev, i = min(GRAYS, key=lambda g: abs(g[0] - v))
            e = (v - lev) * carry	# (more, and the streaks break into dots)
            line.append(i)
        idx.append(line)
    return idx


def aluminum(im):
    w, h = im.size
    # (a square-ish piece across: as wide as 512 of its own rows' scale
    # would be too short a streak -- a third of it, so they stay long)
    piece = im.crop((0, 0, min(w, h * 3 // 2), h))
    band = max(1, h // ROWS // 8)	# (each row's band: thin, its grain kept)
    rows = []
    for r in range(ROWS):
        y = int((r + 0.5) * h / ROWS)
        b = piece.crop((0, max(0, y - band // 2), piece.size[0], min(h, y + band // 2 + 1)))
        rows.append(list(b.resize((W, 1), Image.BOX).getdata()))
    flat = [v for row in rows for v in row]
    mean = sum(flat) / len(flat)
    # (about 0xD4 on average, its spread a little more than the photo's)
    return quant([[0xD4 + (v - mean) * 1.6 for v in row] for row in rows], 0.15)


def silver(im):
    w, h = im.size
    sc = max(1, min(4, w // W, h // ROWS))	# (4 of its pixels to one: the grain thin)
    x0, y0 = (w - W * sc) // 2, (h - ROWS * sc) // 2
    # (an eighth across, then back: each streak drawn out along its row)
    c = im.crop((x0, y0, x0 + W * sc, y0 + ROWS * sc)).resize((W // 8, ROWS), Image.BOX)
    c = c.resize((W, ROWS), Image.BILINEAR)
    px, pb = list(c.getdata()), list(c.filter(ImageFilter.BoxBlur(30)).getdata())
    return quant([[0xDA + (px[r * W + x] - pb[r * W + x]) * 1.6 for x in range(W)]
                  for r in range(ROWS)], 0.1)


def emit(f, name, src, idx):
    f.write("/* %s: from %s */\n" % (name, os.path.basename(src)))
    f.write("#define HAVE_%s8\t1\n" % name.upper())
    f.write("static const unsigned char %s8[%d][%d] = {\n" % (name, ROWS, W))
    for line in idx:
        f.write("{" + ",".join(map(str, line)) + "},\n")
    f.write("};\n")


def main():
    photos = sorted(glob.glob(os.path.join(HERE, "..", "textures", "*.jp*g")))
    brushed = [p for p in photos if "brushed" in os.path.basename(p).lower()]
    plain = [p for p in photos if p not in brushed]
    out = os.path.join(HERE, "metal8.h")
    tiles = []
    if plain:
        tiles.append(("metal", plain[0], aluminum))
    if brushed:
        tiles.append(("silver", brushed[0], silver))
    if not tiles:
        if os.path.exists(out):
            os.remove(out)
        print("mktexture8: no photo in textures/: no Aluminum, no Silver")
        return
    with open(out, "w") as f:
        f.write("/* the photo title bars' tiles: mktexture8.py's -- not in the\n"
                " * repository (stock photos') */\n")
        f.write("#define METAL8_W %d\n#define METAL8_ROWS %d\n" % (W, ROWS))
        for name, src, fn in tiles:
            emit(f, name, src, fn(Image.open(src).convert("L")))
            print("mktexture8: %s -> %s8" % (os.path.basename(src), name))


if __name__ == "__main__":
    main()
