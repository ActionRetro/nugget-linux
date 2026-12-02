#!/usr/bin/env python3
"""Build Mac floppies that boot straight into our loader.

Each disk is a valid (nearly empty) HFS volume, because the Plus ROM mounts
the volume before it runs the boot blocks. Disk 1 holds one file, "Linux",
whose data fork is  [stage 2, padded to 16 KB][compressed image, part 1].
Our boot blocks get the byte offset of that data patched in and read it
with the ROM's .Sony driver.

A compressed image ("stream": the kernel's gzip stream, its ROMfs's, and
their total size) that doesn't fit continues on a disk 2 (not bootable),
in a file "Linux 2":  [512-byte header][compressed image, part 2].
Several streams can share one disk 1 when they differ only after the part
on disk 1 (the same kernel, different ROMfs): each gets its own disk 2,
and which one is inserted at boot picks the system. Stage 2 gets the disk 2
offset, the longest part 2 and a build id patched into its header; each
disk 2 header has the build id, its length and a name for messages.

  mkfloppy.py --header SYSTEM6.image --boot boot.bin --stage2 stage2.bin
              --stream NAME,KIND,FILE [--stream ...] --out disk.dsk
              [--split BYTES]
  writes disk.dsk + disk.image (DiskCopy 4.2), and disk-2.dsk (one stream)
  or disk-2-NAME.dsk (several) + .image when a disk 2 is needed. --split
  caps part 1, to test two disks.
"""
import argparse
import os
import struct
import time
import zlib

import machfs

FORMATS = {'800k': (819200, 1, 0x22), '1440k': (1474560, 3, 0x02)}
BB_CODE = 0x8A               # boot code offset (bbEntry is bra.w to here)
STAGE2_SIZE = 0x4000
MAGIC = b'MacPlusLinuxBoot'  # first 16 bytes of the disk 1 payload
D2_MAGIC = b'MacPlusLinuxDsk2'
D2_HDR_SIZE = 512
S2_PART2_OFF, S2_PART2_LEN, S2_BUILD_ID = 28, 32, 36   # layout.h


def dc42(data, name, encoding, format_byte):
    """Wrap a raw image in a DiskCopy 4.2 header."""
    ck = 0
    for i in range(0, len(data), 2):
        ck = (ck + ((data[i] << 8) | data[i + 1])) & 0xffffffff
        ck = ((ck >> 1) | (ck << 31)) & 0xffffffff
    hdr = bytes([len(name)]) + name.ljust(63, b'\0')
    hdr += struct.pack('>IIIIBBH', len(data), 0, ck, 0, encoding, format_byte, 0x0100)
    return hdr + data


def hfs(name, data, disk_size):
    vol = machfs.Volume()
    vol.name = name
    vol.crdate = vol.mddate = int(time.time()) + 2082844800
    f = machfs.File()
    f.type, f.creator = b'BINA', b'????'
    f.data = data
    vol[name] = f
    return bytearray(vol.write(size=disk_size, align=512, desktopdb=False, bootable=False))


def volume(name, data, disk_size):
    """An HFS volume holding one file; returns (disk, data offset)."""
    disk = hfs(name, data, disk_size)
    off = disk.find(data[:16])
    assert off > 0 and off % 512 == 0, 'data not found or not block aligned'
    assert disk[off:off + len(data)] == data, 'data is not contiguous on disk'
    return disk, off


def fits(name, n, disk_size):
    try:
        hfs(name, bytes(n), disk_size)
        return True
    except machfs.main.OutOfSpaceError:
        return False


def capacity(name, disk_size):
    """Largest single-file size this volume can hold."""
    lo, hi = 0, disk_size
    while hi - lo > 1:
        mid = (lo + hi) // 2
        lo, hi = (mid, hi) if fits(name, mid, disk_size) else (lo, mid)
    return lo


def write(path, disk, name, encoding, format_byte):
    open(path, 'wb').write(disk)
    open(path[:-4] + '.image', 'wb').write(dc42(bytes(disk), name, encoding, format_byte))


def boot_header(src):
    if src.startswith(b'LK'):
        return bytearray(src[:BB_CODE])
    if len(src) >= 84 + BB_CODE and src[0] < 64 and src[82:84] == b'\x01\x00':
        data, tags = struct.unpack_from('>II', src, 64)
        if data >= 1024 and len(src) == 84 + data + tags and src[84:86] == b'LK':
            return bytearray(src[84:84 + BB_CODE])
    raise ValueError('no LK boot block signature in a raw or DiskCopy 4.2 header source')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--header', required=True,
                    help='Mac boot floppy (raw or DiskCopy 4.2) to copy the boot block header from')
    ap.add_argument('--boot', required=True, help='boot block code, assembled at offset 0x8A')
    ap.add_argument('--stage2', required=True, help='stage 2, starts with %r' % MAGIC)
    ap.add_argument('--stream', required=True, action='append',
                    help='NAME,KIND,FILE: a compressed image (KIND names its disk 2)')
    ap.add_argument('--out', required=True, help='disk 1 .dsk path')
    ap.add_argument('--format', choices=FORMATS, default='800k')
    ap.add_argument('--split', type=int, help='at most this many compressed bytes on disk 1')
    a = ap.parse_args()
    assert a.out.endswith('.dsk')

    disk_size, encoding, format_byte = FORMATS[a.format]
    hdr = boot_header(open(a.header, 'rb').read())
    assert len(hdr) == BB_CODE, 'truncated boot block header'
    # The Plus ROM only calls the boot block code (jsr 2(a6)) when the high
    # byte of bbVersion is 0x44 ('D'); otherwise it runs its built-in boot.
    hdr[6] = 0x44

    stage2 = bytearray(open(a.stage2, 'rb').read())
    assert stage2.startswith(MAGIC), 'stage 2 does not start with the magic'
    assert len(stage2) <= STAGE2_SIZE, 'stage 2 too big'
    stage2 = stage2.ljust(STAGE2_SIZE, b'\0')
    streams = []
    for spec in a.stream:
        name, kind, path = spec.split(',', 2)
        streams.append((name, kind, open(path, 'rb').read()))

    n1 = capacity('Linux', disk_size) - STAGE2_SIZE
    if a.split:
        n1 = min(n1, a.split)
    if len(streams) == 1:
        n1 = min(n1, len(streams[0][2]))
    part1 = streams[0][2][:n1]
    for name, _, comp in streams:
        assert len(comp) > n1 or len(streams) == 1, '%s fits on disk 1 alone' % name
        assert comp[:n1] == part1, '%s differs from %s on disk 1' % (name, streams[0][0])
    build_id = zlib.crc32(bytes(stage2) + part1)

    base = a.out[:-4]
    for stale in [f for f in os.listdir(os.path.dirname(a.out) or '.')
                  if f.startswith(os.path.basename(base) + '-2')]:
        os.remove(os.path.join(os.path.dirname(a.out) or '.', stale))
    longest = 0
    d2_off = None
    made = []
    for name, kind, comp in streams:
        part2 = comp[n1:]
        if not part2:
            continue
        out2 = base + ('-2.dsk' if len(streams) == 1 else '-2-%s.dsk' % name)
        d2_hdr = D2_MAGIC + struct.pack('>II', build_id, len(part2)) + kind.encode().ljust(16, b'\0')[:16]
        d2_data = d2_hdr.ljust(D2_HDR_SIZE, b'\0') + part2
        try:
            disk2, off2 = volume('Linux 2', d2_data, disk_size)
        except machfs.main.OutOfSpaceError:
            raise SystemExit('%s too big for two disks: %d bytes left for disk 2'
                             % (name, len(part2)))
        # A locator lets the installers identify disk 2 independently.
        struct.pack_into('>8sI', disk2, 0, b'NuggetD2', off2)
        assert d2_off in (None, off2), 'disk 2 data at different offsets'
        d2_off = off2
        longest = max(longest, len(part2))
        # Disk 2 has no boot blocks, so the ROM ejects it if booted from.
        write(out2, disk2, b'Linux 2', encoding, format_byte)
        made.append((out2, len(part2), off2, len(d2_data)))
    if made:
        struct.pack_into('>III', stage2, S2_PART2_OFF, d2_off, longest, build_id)

    data1 = bytes(stage2) + part1
    disk, data_off = volume('Linux', data1, disk_size)

    code = bytearray(open(a.boot, 'rb').read())
    # boot code starts with: bra.s over two longs, the payload offset and length
    assert code[2:6] == b'PAYL', 'boot code has no PAYL slot at offset 2'
    struct.pack_into('>I', code, 2, data_off)
    struct.pack_into('>I', code, 6, len(data1))
    bb = hdr + code
    assert len(bb) <= 1024, 'boot code too big: %d bytes' % len(bb)
    disk[:len(bb)] = bb
    disk[len(bb):1024] = bytes(1024 - len(bb))
    write(a.out, disk, b'Linux', encoding, format_byte)

    print('wrote %s: boot code %d bytes, payload %d bytes at disk offset 0x%x, %d bytes free'
          % (a.out, len(code), len(data1), data_off, disk_size - data_off - len(data1)))
    for out2, n, off2, size in made:
        print('wrote %s: %d compressed bytes at disk offset 0x%x, %d bytes free'
              % (out2, n, off2 + D2_HDR_SIZE, disk_size - off2 - size))


if __name__ == '__main__':
    main()
