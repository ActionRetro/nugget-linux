#!/usr/bin/env python3
"""mkdisk.py OUT.dsk --boot bb.bin --stage2 stage2.bin --kernel vmlinux.bin
--stext ADDR --end ADDR [--ppc vmlinux-nug601.bin] [--size MB]: a 68030 Mac's boot volume (the SE/30,
the Macintosh TV: mac030/).

An HFS volume (the ROM mounts it before it runs its boot blocks, as the
Plus's does) holding one file, "Linux": [stage 2, padded to 64 KB][the
kernel's binary][the PowerPC card's kernel, if any: stage 2's ppc_boot]. Its boot blocks: a System floppy's header
(floppy/bootblock-header.bin) and bb.S's code, the file's offset and length
patched in. Stage 2's header gets the kernel's place in the file, its size,
_stext and _end. floppy/mkhda.py then makes it a SCSI disk image (the
partition map and our driver), as the Plus's hard disk.
"""
import argparse
import os
import struct
import time

import machfs

HDR = __file__.rsplit('/', 2)[0] + '/floppy/bootblock-header.bin'
BB_CODE = 0x8A
STAGE2_SIZE = 0x10000
S2_KOFF = 28
S2_PKOFF = 44		# (layout.h: the PowerPC kernel's offset in the payload, its size)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--boot', required=True)
    ap.add_argument('--stage2', required=True)
    ap.add_argument('--kernel', required=True)
    ap.add_argument('--stext', required=True)
    ap.add_argument('--end', required=True)
    ap.add_argument('--ppc', help="the PowerPC card's kernel, raw")
    ap.add_argument('--size', type=int, default=16, help='MB')
    a = ap.parse_args()

    s2 = bytearray(open(a.stage2, 'rb').read())
    assert s2[:16] == b'NuggetMac030Boot', 'not stage 2'
    assert len(s2) <= STAGE2_SIZE, 'stage 2 is %d bytes' % len(s2)
    k = open(a.kernel, 'rb').read()
    k += bytes(-len(k) % 4)
    struct.pack_into('>IIII', s2, S2_KOFF, STAGE2_SIZE, len(k), int(a.stext, 0), int(a.end, 0))
    p = open(a.ppc, 'rb').read() if a.ppc else b''
    plen = len(p)	# (its exact size: a gzip'd one's length is in its last 4 bytes)
    p += bytes(-len(p) % 512)
    kpad = k + bytes(-len(k) % 512)	# (the driver reads whole blocks only: the PowerPC kernel starts on one)
    struct.pack_into('>II', s2, S2_PKOFF, STAGE2_SIZE + len(kpad) if p else 0, plen)
    # (with the PowerPC kernel, 4 MB after it for stage 2 to copy the
    # card's ROM to: its nanokernel's interrupt handling, ppc/NOTES.md;
    # ppc/romdump.py takes it out of the disk image)
    # (and 256 KB more for each NuBus slot, 9 to E: the top of its slot space,
    # its card's declaration ROM -- stage2.c's rom_dump; ppc/romdump.py -s)
    dump = (4 << 20) + 6 * 0x40000 if p and os.environ.get('ROMDUMP') else 0	# (ROMDUMP=1 make-mac030.sh)
    struct.pack_into('>II', s2, 52, STAGE2_SIZE + len(kpad) + len(p) if p else 0, dump)
    data = bytes(s2.ljust(STAGE2_SIZE, b'\0')) + (kpad if p else k) + p + bytes(dump)

    vol = machfs.Volume()
    vol.name = 'Nugget'
    vol.crdate = vol.mddate = int(time.time()) + 2082844800
    f = machfs.File()
    f.type, f.creator = b'BINA', b'????'
    f.data = data
    vol['Linux'] = f
    disk = bytearray(vol.write(size=a.size << 20, align=512, desktopdb=False, bootable=False))
    off = disk.find(data[:16])
    assert off > 0 and off % 512 == 0 and disk[off:off + len(data)] == data, 'Linux not contiguous'

    hdr = bytearray(open(HDR, 'rb').read()[:BB_CODE])
    assert hdr[:2] == b'LK'
    hdr[6] = 0x44		# (bbVersion's high byte 'D': the ROM runs our code)
    code = bytearray(open(a.boot, 'rb').read())
    assert code[2:6] == b'PAYL', 'no PAYL in the boot code'
    struct.pack_into('>II', code, 2, off, len(data))
    bb = bytes(hdr) + code
    assert len(bb) <= 1024, 'boot code too big: %d bytes' % len(bb)
    disk[:1024] = bb.ljust(1024, b'\0')
    open(a.out, 'wb').write(disk)
    print('%s: %d MB, stage 2 %d bytes, the kernel %d KB%s, at 0x%x' %
          (a.out, a.size, len(s2), len(k) >> 10,
           ', the PowerPC kernel %d KB' % (len(p) >> 10) if p else '', off))


main()
