#!/usr/bin/env python3
"""The installer's floppy: an 800K HFS volume "Nugget Installer" with the
application from Retro68's MacBinary output, its bundle bit set (so the
Finder shows its icon); the MacBinary file gets the bit too.

  mkdisk.py build/NuggetInstaller.bin build/NuggetInstaller.dsk
  (writes the .dsk and a DiskCopy 4.2 .image next to it)
"""
import struct
import sys
import time

import machfs

HAS_BUNDLE = 0x2000


def crc16(b):            # MacBinary II: CRC-16/XMODEM
    c = 0
    for x in b:
        c ^= x << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021 if c & 0x8000 else c << 1) & 0xffff
    return c


def dc42(data, name):
    ck = 0
    for i in range(0, len(data), 2):
        ck = (ck + ((data[i] << 8) | data[i + 1])) & 0xffffffff
        ck = ((ck >> 1) | (ck << 31)) & 0xffffffff
    hdr = bytes([len(name)]) + name.ljust(63, b'\0')
    hdr += struct.pack('>IIIIBBH', len(data), 0, ck, 0, 1, 0x22, 0x0100)
    return hdr + data


binpath, dsk = sys.argv[1], sys.argv[2]
mb = bytearray(open(binpath, 'rb').read())
name = mb[2:2 + mb[1]].decode('mac_roman')
ftype, creator = bytes(mb[65:69]), bytes(mb[69:73])
dlen, rlen = struct.unpack('>II', mb[83:91])
data = bytes(mb[128:128 + dlen])
roff = 128 + (dlen + 127) // 128 * 128
rsrc = bytes(mb[roff:roff + rlen])

mb[73] |= HAS_BUNDLE >> 8                  # Finder flags, high byte
struct.pack_into('>H', mb, 124, crc16(mb[:124]))
open(binpath, 'wb').write(mb)

vol = machfs.Volume()
vol.name = 'Nugget Installer'
vol.crdate = vol.mddate = int(time.time()) + 2082844800
f = machfs.File()
f.type, f.creator, f.flags = ftype, creator, HAS_BUNDLE
f.data, f.rsrc = data, rsrc
vol[name] = f
disk = vol.write(size=819200, align=512, desktopdb=False)
open(dsk, 'wb').write(disk)
open(dsk[:-4] + '.image', 'wb').write(dc42(disk, b'Nugget Installer'))
print('%s: "%s" (%s/%s, %d bytes of resources)' % (dsk, name, ftype.decode(), creator.decode(), rlen))
