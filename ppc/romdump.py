#!/usr/bin/env python3
"""romdump.py DISK.hda OUT.rom: the PowerPC card's ROM, as stage 2 copied it
to the boot volume (stage2.c's ppc_boot; mkdisk.py's room, layout.h's
S2_DUMPOFF) -- found by stage 2's magic at the payload's start. The ROM is
the card's own (Apple's): never committed (.gitignore: /ppc/*.rom)."""
import struct
import sys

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
open(out, 'wb').write(rom)
print('%s: %d KB from %s at 0x%x, first word %08x' % (out, len(rom) >> 10, disk, p + off,
                                                     struct.unpack_from('>I', rom)[0]))
