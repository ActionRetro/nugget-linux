#!/usr/bin/env python3
"""mkfonts.py OUT.bin BDF...: X11's bitmap fonts (BDF: the Adobe 75 and
100 dpi Helvetica, Times, Courier, New Century Schoolbook, Symbol) as one
file for FLTK's Nugget driver (Fl_Nug_Graphics_Driver.cxx reads it):

  "NUGF" u16 count
  count x font (34 bytes):  family[24] (NUL-padded), u8 style (1 bold, 2 italic),
                 u8 pixel size, u8 ascent, u8 descent, u16 glyphs,
                 u32 glyphs' offset
  glyphs: (by code point, ascending) u16 code, s8 advance, u8 w, u8 h,
          s8 x offset, s8 y offset (the baseline to the bottom row,
          up), u8 0, u32 bits' offset -- rows of (w + 7) / 8 bytes, the
          top bit leftmost

Big-endian (the 68030's). A size made at both 75 and 100 dpi: the first
named kept."""
import struct
import sys

FAMILIES = {"Helvetica": "Helvetica", "Times": "Times", "Courier": "Courier",
            "New Century Schoolbook": "New Century Schoolbook", "Symbol": "Symbol"}


def wanted(c):
    """what a Western page uses: Latin-1 and Extended-A, Greek (and
    Symbol's), punctuation, the euro, trade mark, arrows"""
    return (0x20 <= c < 0x180 or 0x370 <= c < 0x400 or 0x2000 <= c < 0x2070 or
            c in (0x20AC, 0x2122) or 0x2190 <= c < 0x2200)


def parse(path):
    f = {"glyphs": []}
    lines = open(path, encoding="latin-1").read().split("\n")
    i = 0
    g = None
    while i < len(lines):
        t = lines[i].split()
        i += 1
        if not t:
            continue
        k = t[0]
        if k == "FAMILY_NAME":
            f["family"] = " ".join(t[1:]).strip('"')
        elif k == "WEIGHT_NAME":
            f["bold"] = t[1].strip('"').lower() == "bold"
        elif k == "SLANT":
            f["italic"] = t[1].strip('"').upper() in ("I", "O")
        elif k == "PIXEL_SIZE":
            f["px"] = int(t[1])
        elif k == "FONT_ASCENT":
            f["ascent"] = int(t[1])
        elif k == "FONT_DESCENT":
            f["descent"] = int(t[1])
        elif k == "STARTCHAR":
            g = {}
        elif k == "ENCODING":
            g["code"] = int(t[-1])
        elif k == "DWIDTH":
            g["adv"] = int(t[1])
        elif k == "BBX":
            g["w"], g["h"], g["x"], g["y"] = map(int, t[1:5])
        elif k == "BITMAP":
            rows = []
            nb = (g["w"] + 7) // 8
            for _ in range(g["h"]):
                h = lines[i].strip()
                i += 1
                rows.append(bytes.fromhex(h)[:nb].ljust(nb, b"\0"))
            g["bits"] = b"".join(rows)
        elif k == "ENDCHAR":
            if wanted(g.get("code", -1)):
                f["glyphs"].append(g)
            g = None
    return f


def main():
    out, paths = sys.argv[1], sys.argv[2:]
    fonts, seen = [], set()
    for p in paths:
        f = parse(p)
        fam = FAMILIES.get(f["family"], f["family"])
        style = (1 if f.get("bold") else 0) | (2 if f.get("italic") else 0)
        key = (fam, style, f["px"])
        if key in seen:
            continue
        seen.add(key)
        f["family"], f["style"] = fam, style
        fonts.append(f)
    fonts.sort(key=lambda f: (f["family"], f["style"], f["px"]))
    head = b"NUGF" + struct.pack(">H", len(fonts))
    table_len = len(fonts) * 34
    blobs, off = [], len(head) + table_len
    table = b""
    for f in fonts:
        gl = sorted(f["glyphs"], key=lambda g: g["code"])
        recs_len = len(gl) * 12
        bits_off = off + recs_len
        recs, bits = b"", b""
        for g in gl:
            recs += struct.pack(">HbBBbbxI", g["code"], max(-128, min(127, g["adv"])),
                                g["w"], g["h"], g["x"], g["y"], bits_off + len(bits))
            bits += g["bits"]
        if len(bits) & 1:
            bits += b"\0"
        table += struct.pack(">24sBBBBHI", f["family"].encode()[:23], f["style"], f["px"],
                             f["ascent"], f["descent"], len(gl), off)
        blobs.append(recs + bits)
        off += len(recs) + len(bits)
    data = head + table + b"".join(blobs)
    open(out, "wb").write(data)
    print(f"{out}: {len(fonts)} fonts, {len(data)} bytes")


main()
