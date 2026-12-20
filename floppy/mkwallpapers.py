#!/usr/bin/env python3
"""
mkwallpapers.py SRC OUT [--preview DIR]: the desktop's pictures, made from
SRC's images (.png, .jpg) as MacPaint documents in OUT -- the hard disk's
Wallpapers folder (mkfloppy.py --wallpapers), where the desktop's Wallpaper
window finds them. Any MacPaint document put there later works too.

Each picture: the screen's size (512 x 342; a larger one scaled and cut to
fill it), in gray, sharpened a little, then dithered to black and white the
way Bill Atkinson's did for the Mac (three quarters of each pixel's error
passed on, so the lights stay light and the darks dark -- what a dithered
photo on a Mac looked like). A file's name: the image's, its words
capitalized ("love park.png" -> "Love Park"), or NAMES's.

MacPaint's format: a 512-byte header (a version, 38 patterns), then 720
rows of 72 bytes, each row PackBits'd on its own -- the picture in the top
left, white round it.

After the picture, its bits as they are (342 rows of 64 bytes, the
screen's), then "NUGR" -- what the desktop reads at the start, straight
into its own, with nothing to unpack (a dithered photo's PackBits is all
but as big; unpacking it took a quarter of a second). Then a preview for
the desktop's Wallpaper window: "NUGT",
then 114 rows of 22 bytes (170 x 114, a third the size, made from the
image itself and dithered on its own) -- read alone (hfsd's g), not the
whole picture, as you go down the list. (MacPaint reads its 720 rows and
no further.)

A bigger screen's version of a picture (the LC 575's 640 x 480): an image
named as the picture's with its size after ("ladybug640x480.png" for
"ladybug.png") -- made the same way at that size, and put before the bits
as they are: its rows (width / 8 bytes each), its width and height (two
big-endian words), "NUGB". The desktop on a screen that size shows it
whole; the rest of the file as before (MacPaint and the Plus read only
the rest). And before that, the color Macs': its pixels a byte each, the
palette's (userland/nugpal8.h: the cube and its grays), dithered, then its
width and height, "NUGC" -- the 8-bit desktop's, read just before NUGB's.

(Only remade when its image is newer: Atkinson's, in Python, takes a few
seconds a picture.)
"""
import argparse
import os
import re
import struct
import sys

from PIL import Image, ImageFilter, ImageOps

W, H = 512, 342
NAMES = {'cityhall': 'City Hall', 'lovepark': 'Love Park'}


TW, TH = 170, 114		# the preview (nugdesk.c's TH_W, TH_H)


def gray(path, size=(W, H)):
    im = ImageOps.exif_transpose(Image.open(path)).convert('RGB')
    im = ImageOps.fit(im, (W, H), Image.LANCZOS)	# (scaled to cover the screen, the middle kept)
    if size != (W, H):
        im = im.resize(size, Image.LANCZOS)
    g = im.convert('L')
    return g.filter(ImageFilter.UnsharpMask(radius=1.2, percent=50, threshold=2))


def gray_big(path, w, h):
    im = ImageOps.exif_transpose(Image.open(path)).convert('RGB')
    im = ImageOps.fit(im, (w, h), Image.LANCZOS)
    g = im.convert('L')
    return g.filter(ImageFilter.UnsharpMask(radius=1.2, percent=50, threshold=2))


BIG = re.compile(r'^(.*?)(\d+)x(\d+)$')


def big_part(path, w, h):
    """the bigger screen's version: its rows, w, h, then NUGB"""
    bits = atkinson(gray_big(path, w, h))
    out = bytearray(w // 8 * h)
    for i, v in enumerate(bits):
        if v:
            out[i >> 3] |= 0x80 >> (i & 7)
    return bytes(out) + struct.pack('>HH', w, h) + b'NUGB'


def pal8():
    """the color Macs' palette (userland/nugpal8.h's): 768 bytes, r g b"""
    lo = [0x11, 0x22, 0x44, 0x77]
    out = []
    for i in range(256):
        j = i if i < 128 else 255 - i
        if j < 16:
            k, h = (0x55, 0xFF) if j & 8 else (0, 0xAA)
            r, g, b = (h if j & 4 else k), (h if j & 2 else k), (h if j & 1 else k)
            if j == 6:
                g = 0x55
        elif j < 20:
            r = g = b = lo[j - 16]
        else:
            v = j - 20
            r, g, b = v // 36 * 51, v // 6 % 6 * 51, v % 6 * 51
        if i != j:
            r, g, b = 255 - r, 255 - g, 255 - b
        out += [r, g, b]
    return out


# (a picture's reds to make pop, where: its center and radii as fractions of
# the picture -- the ladybug's; the rest of the picture as it is)
POP = {'ladybug': (0.32, 0.465, 0.13, 0.13)}


def pop_reds(im, where):
    """the true reds (hue under 8 of 255, saturated) inside an oval made
    bright and full -- fading out by hue 8, and over the oval's last third,
    no edges: the ladybug red, nothing else changed"""
    cx, cy, rx, ry = where
    W, Hh = im.size
    cx, cy, rx, ry = cx * W, cy * Hh, rx * W, ry * Hh
    h, s, v = im.convert('HSV').split()
    H, S, V = h.load(), s.load(), v.load()
    for y in range(max(0, int(cy - ry)), min(Hh, int(cy + ry) + 1)):
        for x in range(max(0, int(cx - rx)), min(W, int(cx + rx) + 1)):
            r = ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2
            hu, sa, va = H[x, y], S[x, y], V[x, y]
            d = min(hu, 256 - hu)		# (from red, either way round)
            if r >= 1 or sa < 120 or va < 20 or d >= 8:
                continue
            k = (1.0 if d <= 4 else (8 - d) / 4.0) * (1.0 if r < 0.44 else (1 - r) / 0.56)
            V[x, y] = min(255, int(va * (1 + 0.8 * k)))
            S[x, y] = min(255, int(sa + (255 - sa) * k))
    return Image.merge('HSV', (h, s, v)).convert('RGB')


def color_part(path, w, h):
    """the color Macs' version: a byte a pixel, pal8's (the cube and its
    grays: the console's colors left out), dithered -- then w, h, NUGC"""
    im = ImageOps.exif_transpose(Image.open(path)).convert('RGB')
    im = ImageOps.fit(im, (w, h), Image.LANCZOS)
    im = im.filter(ImageFilter.UnsharpMask(radius=1.0, percent=30, threshold=2))
    key = re.sub(r'\d+x\d+$', '', os.path.splitext(os.path.basename(path))[0]).lower()
    if key in POP:
        im = pop_reds(im, POP[key])
    pal = pal8()
    sub = pal[20 * 3:236 * 3] + pal[236 * 3:]	# (20-255: the cube, the grays)
    pi = Image.new('P', (1, 1))
    pi.putpalette(sub + sub[:3] * (256 - len(sub) // 3))
    q = im.quantize(palette=pi, dither=Image.Dither.FLOYDSTEINBERG)
    px = bytes(v + 20 if v < 236 else 20 for v in q.tobytes())	# (the padding: black too)
    return px + struct.pack('>HH', w, h) + b'NUGC'


def atkinson(g):
    """1 black, 0 white, a byte a pixel, row by row"""
    W, H = g.size
    px = [float(v) for v in g.getdata()]
    out = bytearray(W * H)
    for y in range(H):
        row = y * W
        for x in range(W):
            i = row + x
            o = px[i]
            if o >= 128:
                e = (o - 255) / 8
            else:
                e = o / 8
                out[i] = 1
            if x + 1 < W:
                px[i + 1] += e
            if x + 2 < W:
                px[i + 2] += e
            if y + 1 < H:
                j = i + W
                if x:
                    px[j - 1] += e
                px[j] += e
                if x + 1 < W:
                    px[j + 1] += e
                if y + 2 < H:
                    px[j + W] += e
    return out


def packbits(row):
    out, i, n = bytearray(), 0, len(row)
    while i < n:
        j = i
        while j + 1 < n and row[j + 1] == row[i] and j - i < 127:
            j += 1
        if j > i:			# (a run)
            out += bytes([257 - (j - i + 1), row[i]])
            i = j + 1
            continue
        j = i			# (as they are, till a run of 3)
        while j < n and j - i < 128 and not (j + 2 < n and row[j] == row[j + 1] == row[j + 2]):
            j += 1
        out += bytes([j - i - 1]) + bytes(row[i:j])
        i = j
    return bytes(out)


def macpaint(bits):
    hdr = bytearray(512)		# (version 0: no patterns of its own)
    data = bytearray(hdr)
    for y in range(720):
        row = bytearray(72)
        if y < H:
            for b in range(W // 8):
                v = 0
                for k in range(8):
                    v = v << 1 | bits[y * W + b * 8 + k]
                row[b] = v
        data += packbits(row)
    return bytes(data)


def raw(bits):
    out = bytearray(W // 8 * H)
    for i, v in enumerate(bits):
        if v:
            out[i >> 3] |= 0x80 >> (i & 7)
    return bytes(out) + b'NUGR'


TAIL = 4 + TH * 22		# (the preview's bytes, at the end)


def current(dst):
    """made already, in this format (its bits as they are, after it)"""
    try:
        with open(dst, 'rb') as f:
            f.seek(-(TAIL + 4), 2)
            return f.read(4) == b'NUGR'
    except OSError:
        return False


def preview(src):
    bits = atkinson(gray(src, (TW, TH)))
    out = bytearray(b'NUGT')
    for y in range(TH):
        row = bytearray(22)
        for x in range(TW):
            if bits[y * TW + x]:
                row[x >> 3] |= 0x80 >> (x & 7)
        out += row
    return bytes(out)


def name_of(fn):
    base = os.path.splitext(fn)[0]
    if base.lower() in NAMES:
        return NAMES[base.lower()]
    return ' '.join(w[:1].upper() + w[1:] for w in base.replace('_', ' ').replace('-', ' ').split())[:31]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src')
    ap.add_argument('out')
    ap.add_argument('--preview', help='a PNG of each in this folder too')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    made = 0
    imgs = [fn for fn in sorted(os.listdir(a.src)) if fn.lower().endswith(('.png', '.jpg', '.jpeg'))]
    bigs = {}			# (a picture's bigger versions: base -> [(file, w, h)])
    for fn in imgs:
        m = BIG.match(os.path.splitext(fn)[0])
        if m and int(m.group(2)) % 8 == 0:
            bigs.setdefault(m.group(1).lower(), []).append((fn, int(m.group(2)), int(m.group(3))))
    for fn in imgs:
        m = BIG.match(os.path.splitext(fn)[0])
        if m and m.group(1).lower() in {os.path.splitext(f)[0].lower() for f in imgs}:
            continue		# (a version of another: in its file)
        src, dst = os.path.join(a.src, fn), os.path.join(a.out, name_of(fn))
        more = bigs.get(os.path.splitext(fn)[0].lower(), [])
        newest = max([os.path.getmtime(src)] + [os.path.getmtime(os.path.join(a.src, b[0])) for b in more])
        if os.path.exists(dst) and os.path.getmtime(dst) >= newest and not a.preview \
                and current(dst):
            continue
        bits = atkinson(gray(src))
        big = b''.join(color_part(os.path.join(a.src, f), w, h) + big_part(os.path.join(a.src, f), w, h)
                       for f, w, h in more[:1])
        open(dst, 'wb').write(macpaint(bits) + big + raw(bits) + preview(src))
        if a.preview:
            os.makedirs(a.preview, exist_ok=True)
            Image.frombytes('L', (W, H), bytes(255 - 255 * b for b in bits)).save(
                os.path.join(a.preview, name_of(fn) + '.png'))
        made += 1
    print('wallpapers: %d made, in %s' % (made, a.out), file=sys.stderr)


if __name__ == '__main__':
    main()
