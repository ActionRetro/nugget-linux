#!/usr/bin/env python3
"""romdump.py DISK.hda OUT.rom: the PowerPC card's ROM, as stage 2 copied it
to the boot volume (stage2.c's ppc_boot; mkdisk.py's room, layout.h's
S2_DUMPOFF) -- found by stage 2's magic at the payload's start. The ROM is
the card's own (Apple's): never committed (.gitignore: /ppc/*.rom)."""
import struct
import sys

slots = sys.argv[1] == '-s'
if slots:
    sys.argv.pop(1)
disk, out = sys.argv[1:3]
d = open(disk, 'rb').read()
p = d.find(b'NuggetMac030Boot')
while p >= 0 and p % 512:
    p = d.find(b'NuggetMac030Boot', p + 1)
assert p >= 0, 'no stage 2 in ' + disk
off, size = struct.unpack_from('>II', d, p + 52)
assert off and size, 'no room for a ROM in this image'
rom = d[p + off:p + off + size]
assert any(rom), 'the room is empty: the card has not written it yet'
if slots:
    # (-s: OUT a prefix -- each NuBus card's declaration ROM, stage2.c's
    # rom_dump's 256 KB of each slot's top, 9 to E, after the 4 MB: the
    # bytes on its lanes (ByteLanes, its last byte: n of 0-3 is the
    # address mod 4), as MAME keeps them; trimmed to a power of two)
    import zlib
    for n in range(6):
        raw = rom[(4 << 20) + n * 0x40000:(4 << 20) + (n + 1) * 0x40000]
        if not any(raw):
            print('slot %X: empty' % (9 + n))
            continue
        bl = raw[-1]
        lanes = [i for i in range(4) if bl & (1 << i)]
        if (bl >> 4) != (~bl & 15):
            print('slot %X: ByteLanes %02x not valid' % (9 + n, bl))
        b = bytes(raw[i] for i in range(len(raw)) if i % 4 in lanes)
        f = '%s-slot%X.bin' % (out, 9 + n)
        open(f, 'wb').write(b)
        for k in (0x2000, 0x4000, 0x8000, 0x10000, 0x20000, 0x40000):
            if k <= len(b):
                print('slot %X: lanes %s, last %d KB crc %08x' % (9 + n, lanes, k >> 10, zlib.crc32(b[-k:])))
    rom = rom[:4 << 20]
open(out, 'wb').write(rom)
print('%s: %d KB from %s at 0x%x, first word %08x' % (out, len(rom) >> 10, disk, p + off,
                                                     struct.unpack_from('>I', rom)[0]))
