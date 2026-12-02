#!/usr/bin/env python3
"""Relocate the romfs's flat programs ahead of time (make-lisa.sh, after
mkimage.sh): prereloc.py IMAGE.BIN SYSTEM.MAP [SKEW]

On the Lisa a program loads at the same addresses every time: its code runs
in place in the romfs (which the kernel moves to __bss_stop at boot), and
its data is the new process's first MMU window, at 0x200000 (the data at
0x200020: one word for the shared library slot, then 32-byte aligned). So
binfmt_flat's relocation of the GOT and the data's pointers gives the same
answer each exec: BusyBox's 2,280 GOT entries were a seventh of its start.

Done here instead, into the file's data in the image, with the addresses it
assumed in the header's filler (fs/binfmt_flat.c, CONFIG_NUGGET): the loader
skips its loops when it gets those addresses, and undoes these first when it
doesn't (lisa_mmu=off, a file copied elsewhere), so it's never wrong.

SKEW (testing): add it to the data address assumed, so that every exec takes
the undo path.
"""
import struct
import sys

MAGIC = 0x4e675052          # 'NgPR'
HDR = 64
WIN_DATA = 0x200000         # mmu.c: WIN_FIRST << 17
DATA_START_OFFSET_WORDS = 1  # binfmt_flat.c (no CONFIG_BINFMT_FLAT_NO_DATA_START_OFFSET)
FLAT_DATA_ALIGN = 0x20
FLAT_FLAG_RAM, FLAT_FLAG_GOTPIC, FLAT_FLAG_GZIP, FLAT_FLAG_GZDATA = 1, 2, 4, 8


def bss_stop(sysmap):
    for line in open(sysmap):
        a, _, n = line.split()[:3]
        if n == '__bss_stop':
            return int(a, 16)
    sys.exit('prereloc: no __bss_stop in ' + sysmap)


def files(img, off):
    """(name, offset of its data in img, size) of each regular file"""
    out, seen = [], set()

    def name(o):
        return img[o:img.index(b'\0', o)].decode(errors='replace')

    def walk(o, path):
        while o and o not in seen:
            seen.add(o)
            nxt, spec, size, _ = struct.unpack('>IIII', img[off + o:off + o + 16])
            nm = name(off + o + 16)
            typ = nxt & 7
            data = o + 16 + ((len(nm.encode()) + 16) & ~15)
            if typ == 1 and nm not in ('.', '..'):
                walk(spec, path + '/' + nm)
            elif typ == 2:
                out.append((path + '/' + nm, data, size))
            o = nxt & ~15
    first = 16 + ((len(name(off + 16).encode()) + 16) & ~15)
    walk(first, '')
    return out


def main():
    path, sysmap = sys.argv[1], sys.argv[2]
    skew = int(sys.argv[3], 0) if len(sys.argv) > 3 else 0
    img = bytearray(open(path, 'rb').read())
    off = img.find(b'-rom1fs-')
    if off < 0:
        sys.exit('prereloc: no romfs in ' + path)
    base = bss_stop(sysmap)
    done = []
    for name, data, size in files(img, off):
        f = off + data
        if size < HDR or img[f:f + 4] != b'bFLT':
            continue
        (rev, entry, data_start, data_end, bss_end, stack, reloc_start, nrelocs,
         flags) = struct.unpack('>IIIIIIIII', img[f + 4:f + 40])
        if rev != 4 or not flags & FLAT_FLAG_GOTPIC or \
           flags & (FLAT_FLAG_RAM | FLAT_FLAG_GZIP | FLAT_FLAG_GZDATA):
            continue
        tlen = data_start - HDR          # (binfmt_flat's text_len: the code, no header)
        start_code = base + data + HDR
        datapos = (WIN_DATA + 4 * DATA_START_OFFSET_WORDS + FLAT_DATA_ALIGN - 1) & \
            ~(FLAT_DATA_ALIGN - 1)
        datapos += skew
        data_len = data_end - data_start
        bss_len = bss_end - data_end
        limit = data_len + bss_len + tlen   # (calc_reloc's: start_brk - start_data + text_len)

        def reloc(r):
            if r > limit:
                raise ValueError('reloc %#x outside %s' % (r, name))
            return r + start_code if r < tlen else r - tlen + datapos

        def u32(o):
            return struct.unpack('>I', img[f + o:f + o + 4])[0]

        def put(o, v):
            img[f + o:f + o + 4] = struct.pack('>I', v)

        new = {}
        o = data_start                   # the GOT, to its -1
        while u32(o) != 0xffffffff:
            r = u32(o)
            if r:
                new[o] = reloc(r)
            o += 4
            if o >= data_end:
                raise ValueError('the GOT of %s has no end' % name)
        for i in range(nrelocs):         # the data's own pointers
            rp = reloc(u32(reloc_start + 4 * i))
            if not datapos <= rp < datapos + data_len:
                raise ValueError('%s: a relocation outside its data' % name)
            o = data_start + rp - datapos
            v = u32(o)
            if o in new:
                raise ValueError('%s: a pointer relocated twice' % name)
            if v:
                new[o] = reloc(v)
        for o, v in new.items():
            put(o, v)
        struct.pack_into('>III', img, f + 44, MAGIC, datapos, start_code)
        done.append('%s (%d)' % (name.rsplit('/', 1)[-1], len(new)))
    # the superblock's checksum: the first 512 bytes sum to 0 (init's
    # header, at least, is in them)
    n = min(512, struct.unpack('>I', img[off + 8:off + 12])[0]) // 4
    struct.pack_into('>I', img, off + 12, 0)
    total = sum(struct.unpack('>%dI' % n, img[off:off + 4 * n])) & 0xffffffff
    struct.pack_into('>I', img, off + 12, (-total) & 0xffffffff)
    open(path, 'wb').write(img)
    print('prereloc: %d programs relocated ahead (romfs at %#x): %s' %
          (len(done), base, ', '.join(done)))


main()
