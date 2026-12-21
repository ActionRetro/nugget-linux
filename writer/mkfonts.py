#!/usr/bin/env python3
"""NugWrite's fonts: X11's Adobe 75-dpi bitmap fonts (Times, Helvetica,
Courier, New Century Schoolbook; font-adobe-75dpi, freely redistributable
under Adobe's notice), as a C header of strikes, one per face.

  mkfonts.py OUT.h DIR SPEC
  DIR: the .pcf.gz fonts (MacPorts' /opt/local/share/fonts/75dpi), or
  font-adobe-75dpi's .bdf sources (make-writer.sh fetches them); SPEC: families, styles and sizes, as
  "THCN:R,B,I,BI:8,10,12,14,18,24" (T Times, H Helvetica, C Courier,
  N New Century Schoolbook).

Each face is deflated, and inflated by the app the first time a document
uses it (face() says its layout). The Windows-1252 characters 0x80-0x9F that
documents use (curly quotes, dashes, the ellipsis, the bullet, the euro)
aren't in the ISO 8859-1 fonts: made here from glyphs that are.
The generated header is never committed (the fonts are fetched).
"""
import gzip
import io
import sys
import zlib

import os

from PIL import BdfFontFile, Image, ImageFont, PcfFontFile

FAM = {'T': 'tim', 'H': 'helv', 'C': 'cour', 'N': 'ncen'}
STY = {'R': 0, 'B': 1, 'I': 2, 'BI': 3}
OBL = {'R': 'R', 'B': 'B', 'I': 'O', 'BI': 'BO'}	# (Helvetica, Courier: oblique)


def load(d, fam, sty, size):
    s = OBL[sty] if fam in 'HC' else sty
    p = '%s/%s%s%02d-ISO8859-1.pcf.gz' % (d, FAM[fam], s, size)
    if os.path.exists(p):
        f = PcfFontFile.PcfFontFile(io.BytesIO(gzip.open(p).read()))
    else:	# (font-adobe-75dpi's own sources: BDF, Latin-1)
        f = BdfFontFile.BdfFontFile(open('%s/%s%s%02d.bdf' % (d, FAM[fam], s, size), 'rb'))
    g = {}
    for c in range(32, 256):
        e = f.glyph[c] if c < len(f.glyph) else None
        if e is None:
            continue
        dx, dst, src, im = e
        # (x0: left offset; y0: top, negative above the baseline)
        g[c] = [dx[0], dst[0], dst[1], im.convert('1') if im.size[0] and im.size[1] else None]
    return g


def load_outline(path, size, embolden=False):
    """an outline font (TTF/OTF) at size pixels, a bitmap each: FreeType's
    monochrome rendering, hinted (crisp at screen sizes)"""
    f = ImageFont.truetype(path, size)
    g = {}
    for c in range(32, 256):
        if 0x80 <= c < 0xA0:
            u = CP80[c - 0x80]
            if not u:
                continue
        else:
            u = c
        ch = chr(u)
        try:
            if not f.getmask(ch).getbbox() and c != 32 and c != 0xA0:
                continue			# (not in the font: made below, or none)
        except Exception:
            continue
        adv = int(f.getlength(ch) + 0.5)
        m, (ox, oy) = f.getmask2(ch, mode='1', anchor='ls')
        im = Image.frombytes('1', m.size, bytes(m)) if m.size[0] and m.size[1] else None
        if im is not None:
            im = Image.new('L', m.size)
            im.putdata([255 if v else 0 for v in m])
            im = im.convert('1')
            bb = im.getbbox()
            if bb:
                im = im.crop(bb)
                ox += bb[0]
                oy += bb[1]
            else:
                im = None
        if im is not None and embolden:	# (no bold of its own: a pixel smeared right)
            w, h = im.size
            b = Image.new('1', (w + 1, h), 0)
            b.paste(im, (0, 0))
            b.paste(im, (1, 0), im)
            im = b
            adv += 1
        g[c] = [adv, ox, oy, im]
    return g


CP80 = [0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0, 0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013,
        0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178]


def blank(w, h):
    return Image.new('1', (max(w, 1), max(h, 1)), 0)


def synth(g):
    """cp1252's 0x80-0x9F from the font's own glyphs"""
    def have(c):
        return c in g and g[c][3] is not None

    def put(c, adv, x0, y0, im):
        g[c] = [adv, x0, y0, im]

    def copy(c, src):
        if src in g:
            g[c] = list(g[src])

    def concat(c, a, b):		# two glyphs side by side (Œ, œ)
        if not (have(a) and have(b)):
            return
        A, B = g[a], g[b]
        top = min(A[2], B[2])
        bot = max(A[2] + A[3].size[1], B[2] + B[3].size[1])
        w = A[0] + B[1] + B[3].size[0]
        im = blank(w, bot - top)
        im.paste(A[3], (A[1], A[2] - top))
        im.paste(B[3], (A[0] + B[1], B[2] - top))
        put(c, A[0] + B[0], 0, top, im)

    def flipped(src):		# a comma turned round: an opening quote
        return src.transpose(Image.ROTATE_180)

    comma = g.get(ord(','))
    cap = -g[ord('H')][2] if have(ord('H')) else 9
    if comma and comma[3] is not None:
        cw, ch = comma[3].size
        y = -cap
        put(0x92, comma[0], comma[1], y, comma[3])			# ’
        put(0x91, comma[0], comma[1], y, flipped(comma[3]))		# ‘
        two = blank(cw * 2 + 1, ch)
        two.paste(comma[3], (0, 0)); two.paste(comma[3], (cw + 1, 0))
        put(0x94, comma[0] + cw + 1, comma[1], y, two)		# ”
        put(0x93, comma[0] + cw + 1, comma[1], y, flipped(two))	# “
        put(0x82, *comma)						# ‚
        put(0x84, comma[0] + cw + 1, comma[1], comma[2], two)	# „
    if have(ord('.')):
        p = g[ord('.')]
        pw = p[0]
        im = blank(pw * 3, p[3].size[1])
        for i in range(3):
            im.paste(p[3], (p[1] + i * pw, 0))
        put(0x85, pw * 3, 0, p[2], im)					# …
    hy = g.get(ord('-'))
    if hy and hy[3] is not None:
        hh = hy[3].size[1]
        for c, ref in ((0x96, 'n'), (0x97, 'M')):			# – —
            w = g[ord(ref)][0] if ord(ref) in g else 8
            im = Image.new('1', (w, hh), 1)
            put(c, w, 0, hy[2], im)
    if have(ord('x')):
        xh = -g[ord('x')][2]
        d = max(3, (xh + 1) // 2)
        im = blank(d, d)
        px = im.load()
        r = d / 2.0
        for yy in range(d):
            for xx in range(d):
                if (xx + .5 - r) ** 2 + (yy + .5 - r) ** 2 <= r * r + .25:
                    px[xx, yy] = 1
        adv = d + 3
        put(0x95, adv, 1, -(xh + d) // 2, im)				# •
    if have(ord('C')):						# € (a C with two bars)
        C = g[ord('C')]
        im = C[3].copy()
        w, h = im.size
        px = im.load()
        for yy in (h // 2 - 1, h // 2 + 1):
            for xx in range(0, max(2, w * 2 // 3)):
                px[xx, yy] = 1
        put(0x80, C[0], C[1], C[2], im)
    concat(0x8C, ord('O'), ord('E'))
    concat(0x9C, ord('o'), ord('e'))
    for c, s in ((0x83, 'f'), (0x86, '+'), (0x87, '+'), (0x88, '^'), (0x89, '%'),
                 (0x8A, 'S'), (0x8B, '<'), (0x8E, 'Z'), (0x98, '~'), (0x99, 'T'),
                 (0x9A, 's'), (0x9B, '>'), (0x9E, 'z'), (0x9F, 'Y')):
        if c not in g:
            copy(c, ord(s))


def face(d, fam, sty, size, g=None):
    """a face as NugWrite keeps it once inflated: for characters 32-255,
    7 bytes each (where its rows start, big-endian; its advance; its left
    offset; its top, from the baseline, negative above; its width and
    height), then each glyph's rows, (w + 7) / 8 bytes each, the top bit
    leftmost -- deflated (zlib's raw deflate: the app's inflate, as for a
    .docx's)"""
    if g is None:
        g = load(d, fam, sty, size)
    synth(g)
    ink = [v for v in g.values() if v[3] is not None]
    asc = max([-v[2] for v in ink] + [1])
    desc = max([v[2] + v[3].size[1] for v in ink] + [0])
    head, rows = bytearray(), bytearray()
    for c in range(32, 256):
        v = g.get(c)
        if v is None:
            head += bytes([0xFF, 0xFF, 0, 0, 0, 0, 0])
            continue
        off = len(rows)
        w, h = (v[3].size if v[3] is not None else (0, 0))
        if v[3] is not None:
            rb = (w + 7) // 8
            px = v[3].load()
            for y in range(h):
                for b in range(rb):
                    byte = 0
                    for k in range(8):
                        x = b * 8 + k
                        if x < w and px[x, y]:
                            byte |= 0x80 >> k
                    rows.append(byte)
        head += bytes([off >> 8, off & 255, v[0] & 255, v[1] & 255, v[2] & 255, w, h])
    raw = bytes(head + rows)
    assert len(raw) < 65536 + 224 * 7
    co = zlib.compressobj(9, zlib.DEFLATED, -15)
    z = co.compress(raw) + co.flush()
    return dict(fam=fam, sty=sty, size=size, asc=asc, desc=desc, raw=len(raw), z=z)


def main():
    """mkfonts.py OUT.h DIR SPEC [OUTLINES SIZES]: OUTLINES a file of
    families, a line each -- "Name|R=file|B=file|I=file|BI=file" (a style
    missing: the one without bold, emboldened) -- drawn at SIZES"""
    out, d, spec = sys.argv[1], sys.argv[2], sys.argv[3]
    fams, stys, sizes = spec.split(':')
    names = [n for k, n in (('T', 'Times'), ('H', 'Helvetica'), ('C', 'Courier'),
                            ('N', 'Century Schoolbook'))]
    faces = []
    for f in fams:
        for s in stys.split(','):
            for z in sizes.split(','):
                F = face(d, f, s, int(z))
                F['fi'] = 'THCN'.index(f)
                faces.append(F)
    if len(sys.argv) > 5:
        base = os.path.dirname(os.path.abspath(sys.argv[4]))
        for line in open(sys.argv[4]):
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            parts = line.split('|')
            files = dict(p.split('=', 1) for p in parts[1:])
            fi = len(names)
            names.append(parts[0])
            for s in ('R', 'B', 'I', 'BI'):
                path, emb = files.get(s), False
                if not path:
                    path, emb = files.get('I' if s == 'BI' and 'I' in files else 'R'), s in ('B', 'BI')
                path = os.path.join(sys.argv[6] if len(sys.argv) > 6 else base, path)
                for z in sys.argv[5].split(','):
                    g = load_outline(path, int(z), emb)
                    F = face(d, 'T', s, int(z), g)
                    F['fi'] = fi
                    faces.append(F)
    o = ['/* NugWrite\'s fonts: made by mkfonts.py -- X11\'s Adobe 75-dpi fonts',
         ' * (Copyright (c) 1984, 1987 Adobe Systems Incorporated; 1988, 1991',
         ' * Digital Equipment Corporation: permission to use, copy and distribute',
         ' * granted with this notice), and outline fonts drawn as bitmaps (their',
         ' * licenses: writer/fonts.txt). Not committed: made at build time. */']
    tot = 0
    for i, F in enumerate(faces):
        o.append('static const unsigned char fz%d[] = {%s};' % (i, ','.join(str(b) for b in F['z'])))
        tot += len(F['z'])
    o.append('#define NW_NFACES %d' % len(faces))
    o.append('#define NW_NFAM %d' % len(names))
    o.append('static const char *const nw_fam_names[NW_NFAM] = { %s };' %
             ', '.join('"%s"' % n for n in names))
    o.append('static const struct nwface_z nw_zfaces[] = {')
    for i, F in enumerate(faces):
        o.append('\t{ %d, %d, %d, %d, %d, %d, %d, fz%d },' % (
            F['fi'], STY[F['sty']], F['size'], F['asc'], F['desc'], F['raw'], len(F['z']), i))
    o.append('};')
    open(out, 'w').write('\n'.join(o) + '\n')
    sys.stderr.write('mkfonts: %d faces of %d families, %d bytes deflated\n' % (len(faces), len(names), tot))


main()
