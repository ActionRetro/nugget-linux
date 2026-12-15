#!/usr/bin/env python3
"""mkhda030.py BOOT.dsk DRIVER.bin ROOT.ext2 OUT.hda: the 68030 Macs' SCSI
disk image (the BlueSCSI's HD00_512.hda). As floppy/mkhda.py makes the
Plus's -- block 0 the Driver Descriptor Map, an Apple partition map, our
driver (floppy/scsidrvr.S: the ROM loads it, it serves the boot volume) and
the HFS boot volume (mkdisk.py's: the boot blocks, "Linux") -- with a fourth
partition after it: Linux's root, ext2. Linux numbers them in the map's
order: sda1 the map, sda2 the driver, sda3 the boot volume, sda4 the root
(stage 2's root=/dev/sda4).
"""
import struct
import sys

MAP_BLOCKS = 63			# the partition map's partition: blocks 1-63
DRV_START = 64
DRV_BLOCKS = 32
HFS_START = DRV_START + DRV_BLOCKS
NPART = 4


def checksum(data):
    """Apple's driver checksum (pmBootCksum)"""
    s = 0
    for b in data:
        s = (s + b) & 0xFFFF
        s = ((s << 1) | (s >> 15)) & 0xFFFF
    return s or 0xFFFF


def entry(start, size, name, kind, status, boot=b''):
    e = struct.pack('>2sHIII32s32sIII', b'PM', 0, NPART, start, size,
                    name.encode(), kind.encode(), 0, size, status)
    if boot:		# pmLgBootStart, pmBootSize, pmBootAddr, ... pmBootCksum
        e += struct.pack('>IIIIIII', 0, len(boot), 0, 0, 0, 0, checksum(boot))
    return e.ljust(512, b'\0')


def main():
    hd, drv, root, out = sys.argv[1:5]
    vol = open(hd, 'rb').read()
    code = bytearray(open(drv, 'rb').read())
    ext2 = open(root, 'rb').read()
    assert len(vol) % 512 == 0 and len(ext2) % 512 == 0 and len(code) <= DRV_BLOCKS * 512
    vol_blocks = len(vol) // 512
    root_blocks = len(ext2) // 512
    i = code.index(b'NUGSCSI0') + 8
    code[i:i + 8] = struct.pack('>II', HFS_START, vol_blocks)
    code = bytes(code).ljust((len(code) + 511) & ~511, b'\0')
    root_start = HFS_START + vol_blocks
    total = root_start + root_blocks

    ddm = struct.pack('>2sHIHHIH', b'ER', 512, total, 1, 1, 0, 1)
    ddm += struct.pack('>IHH', DRV_START, len(code) // 512, 1)
    disk = bytearray(ddm.ljust(512, b'\0'))
    disk += entry(1, MAP_BLOCKS, 'Apple', 'Apple_partition_map', 0x37)
    disk += entry(DRV_START, DRV_BLOCKS, 'Macintosh', 'Apple_Driver', 0x7F, code)
    disk += entry(HFS_START, vol_blocks, 'Nugget', 'Apple_HFS', 0x37)
    disk += entry(root_start, root_blocks, 'Nugget root', 'Apple_UNIX_SVR2', 0x37)
    disk = disk.ljust(DRV_START * 512, b'\0')
    disk += code.ljust(DRV_BLOCKS * 512, b'\0')
    disk += vol
    disk += ext2
    open(out, 'wb').write(disk)
    print('wrote %s: %d blocks (%d MB); boot volume at %d, root (ext2, %d MB) at %d'
          % (out, total, total >> 11, HFS_START, root_blocks >> 11, root_start))


main()
