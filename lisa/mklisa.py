#!/usr/bin/env python3
"""mklisa.py: bootable 400K Lisa floppies (DiskCopy 4.2, for MAME and for
writing to real disks).

    mklisa.py BOOT.bin STAGE2.bin STREAM.bin OUT.dc42

Disk 1: sector 0 the boot block (tagged $AAAA), sectors 1-32 stage 2 (its
header gets the lengths and a build number), then the stream (gzip streams
and their total size, see stage2.c). If the stream doesn't fit, the rest
goes on disk 2 (OUT-2.dc42): sector 0 a header ("NuggetLisaDisk2", the
build number, its length), the rest from sector 1. Layout as in layout.h.

    mklisa.py --profile PFBOOT.bin STAGE2.bin IMAGE.bin OUT.image

A 5 MB ProFile image (for an ESProFile, as nugget-lisa.image: 9728 blocks of 532
bytes, each its 20 tag bytes then its 512 of data), laid out the same: the
ProFile boot block in block 0, stage 2 in 1-32, and from 33 the kernel and
its ROMfs as they are (mkimage.sh's image.bin: S2_RAW, no unpacking).

    mklisa.py --profile PFBOOT.bin STAGE2.bin IMAGE.bin OUT.image [FILE...]

After the boot area, /dev/profile's: pfs's filesystem (pfs.c), named
"ProFile", with the FILEs in its top folder (the desktop's apps that live
there: Scribble...). The swap area, the disk's last 2048 blocks, is left
empty.
"""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkdc42  # noqa: E402

S2_SECTORS = 32
PAYLOAD_SECTOR = 1 + S2_SECTORS
S2_PAYLOAD_LEN, S2_PART2_LEN, S2_BUILD_ID, S2_FLAGS = 16, 24, 28, 32
S2_RAW = 1


def disk():
    return bytearray(mkdc42.SECTORS * 512), bytearray(mkdc42.SECTORS * 12)


PF_BLOCKS = 9728
BOOT_AREA = 4096  # blocks kept for booting (2 MB); the rest for pfs's files and swap


def stage2(s2, len1, len2, build, flags=0):
    if len(s2) > S2_SECTORS * 512:
        sys.exit('stage 2: %d bytes, more than %d' % (len(s2), S2_SECTORS * 512))
    if s2[:14] != b'NuggetLisaBoot':
        sys.exit('stage 2: no header')
    s2 = bytearray(s2)
    s2[S2_PAYLOAD_LEN:S2_PAYLOAD_LEN + 4] = struct.pack('>I', len1)
    s2[S2_PART2_LEN:S2_PART2_LEN + 4] = struct.pack('>I', len2)
    s2[S2_BUILD_ID:S2_BUILD_ID + 4] = struct.pack('>I', build)
    s2[S2_FLAGS:S2_FLAGS + 4] = struct.pack('>I', flags)
    return s2


PF_SWAP = 2048   # the swap area (profile.c): the disk's last 1 MB
PFS_END, PFS_RSV = 0xffff, 0xfffe


def pfs(files, nb=0, name=b'ProFile'):
    """/dev/profile's blocks (profile.c: after the boot area, before the swap
    area), as pfs.c's format would have them: the FILEs in the top folder,
    a directory among them as a folder of its files (and its folders). nb
    and name: another disk's (amiga/mkapps.py's floppies)."""
    if not nb:
        nb = PF_BLOCKS - BOOT_AREA
        if nb >= 2 * PF_SWAP:
            nb -= PF_SWAP
    mb = (nb * 2 + 511) // 512
    root = 1 + mb
    fat = [0] * nb
    for b in range(root):
        fat[b] = PFS_RSV
    area = bytearray(nb * 512)
    st = {'nxt': root + 1}

    def chain(n):
        """n blocks in a row, chained: the first (0 for none)"""
        first = st['nxt'] if n else 0
        if st['nxt'] + n > nb:
            sys.exit('pfs: no room')
        for i in range(n):
            fat[first + i] = first + i + 1 if i < n - 1 else PFS_END
        st['nxt'] += n
        return first

    def folder(paths, at):
        """a folder's entries, 8 a block, at its first block (more chained)"""
        ents = b''
        for path in sorted(paths, key=lambda p: os.path.basename(p).lower()):
            name = os.path.basename(path).encode()
            if len(name) > 31:
                sys.exit('pfs: %s: the name is too long' % path)
            if os.path.isdir(path):
                kids = [os.path.join(path, k) for k in os.listdir(path) if not k.startswith('.')]
                first = chain(max(1, (len(kids) + 7) // 8))
                folder(kids, first)
                ents += name.ljust(48, b'\0') + struct.pack('>IHH', 0, first, 0o755) + b'd' + bytes(7)
                continue
            data = open(path, 'rb').read()
            mode = os.stat(path).st_mode & 0o777
            kind = b'a' if mode & 0o111 else b't' if b'\0' not in data[:512] else b'f'
            n = (len(data) + 511) // 512
            first = chain(n)
            area[first * 512:first * 512 + len(data)] = data
            ents += name.ljust(48, b'\0') + struct.pack('>IHH', len(data), first, mode) + kind + bytes(7)
        b = at
        while ents:		# (8 entries a block, the folder's chain)
            area[b * 512:b * 512 + min(len(ents), 512)] = ents[:512]
            ents = ents[512:]
            if ents and fat[b] == PFS_END:
                sys.exit('pfs: a folder with more entries than its blocks')
            b = fat[b] if ents else b

    if len(files) > 8:
        sys.exit('pfs: at most 8 things in the top folder')
    fat[root] = PFS_END
    folder(files, root)
    sb = b'NUGPFS1\0' + struct.pack('>IIHH', nb, 1, mb, root) + name.ljust(32, b'\0')
    area[0:len(sb)] = sb
    area[512:512 + nb * 2] = struct.pack('>%dH' % nb, *fat)
    return area


def profile(boot, s2, stream, out, files=()):
    if len(boot) > 512:
        sys.exit('boot block: %d bytes, more than 512' % len(boot))
    if PAYLOAD_SECTOR + (len(stream) + 511) // 512 > BOOT_AREA:
        sys.exit('image: %d bytes, more than the boot area holds' % len(stream))
    s2 = stage2(s2, len(stream), 0, int(time.time()) & 0xffffffff, S2_RAW)
    payload = bytearray(boot.ljust(512, b'\0')) + s2.ljust(512 * S2_SECTORS, b'\0') + stream
    payload = payload.ljust(BOOT_AREA * 512, b'\0') + pfs(files)
    with open(out, 'wb') as f:
        for b in range(PF_BLOCKS):
            tags = bytearray(20)
            if b == 0:
                tags[4:6] = b'\xaa\xaa'
            f.write(tags + payload[512 * b:512 * (b + 1)].ljust(512, b'\0'))
    print('wrote %s: %d blocks, the image in %d, the ProFile\'s files: %s' %
          (out, PF_BLOCKS, PAYLOAD_SECTOR + (len(stream) + 511) // 512,
           ' '.join(os.path.basename(f) for f in files) or 'none'))


def main():
    if sys.argv[1] == '--profile':
        boot, s2, stream = (open(f, 'rb').read() for f in sys.argv[2:5])
        return profile(boot, s2, stream, sys.argv[5], sys.argv[6:])
    boot, s2, stream = (open(f, 'rb').read() for f in sys.argv[1:4])
    out = sys.argv[4]
    if len(boot) > 512:
        sys.exit('boot block: %d bytes, more than 512' % len(boot))
    room1 = (mkdc42.SECTORS - PAYLOAD_SECTOR) * 512
    room2 = (mkdc42.SECTORS - 1) * 512
    part1, part2 = stream[:room1], stream[room1:]
    if len(part2) > room2:
        sys.exit('image: %d bytes, more than two disks hold (%d)' % (len(stream), room1 + room2))
    build = int(time.time()) & 0xffffffff
    s2 = stage2(s2, len(part1), len(part2), build)
    data, tags = disk()
    data[:len(boot)] = boot
    data[512:512 + len(s2)] = s2
    data[PAYLOAD_SECTOR * 512:PAYLOAD_SECTOR * 512 + len(part1)] = part1
    tags[4:6] = b'\xaa\xaa'
    mkdc42.write(out, data, tags)
    print('wrote %s: %d bytes of the image' % (out, len(part1)))
    out2 = out[:-5] + '-2.dc42' if out.endswith('.dc42') else out + '-2'
    if part2:
        data, tags = disk()
        data[:24] = b'NuggetLisaDisk2\0' + struct.pack('>II', build, len(part2))
        data[512:512 + len(part2)] = part2
        mkdc42.write(out2, data, tags)
        print('wrote %s: %d bytes, %d free' % (out2, len(part2), room2 - len(part2)))
    elif os.path.exists(out2):
        os.unlink(out2)


if __name__ == '__main__':
    main()
