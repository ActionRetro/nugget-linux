#!/usr/bin/env python3
"""Wrap a bootable HFS volume in a whole SCSI disk for the Plus, SE and Classic.
For BlueSCSI (as HD00_512.hda) and Snow, or MAME (-hard). Block 0 the
Driver Descriptor Map, then an Apple partition map, the driver
(scsidrvr.S: the Plus ROM loads and runs it) and the HD image, unchanged,
as the HFS partition. The driver is told where that is."""
import argparse
import errno
import os
import struct
from pathlib import Path

MAP_BLOCKS = 63			# the partition map's partition: blocks 1-63
DRV_START = 64
DRV_BLOCKS = 32
HFS_START = DRV_START + DRV_BLOCKS


def copy_volume(src, dst, size):
    """Preserve holes in machfs images without assuming free blocks are empty."""
    origin = dst.tell()
    pos = 0
    sparse = hasattr(os, 'SEEK_DATA') and hasattr(os, 'SEEK_HOLE')
    zeros = bytes(1024 * 1024)
    while pos < size:
        end = size
        if sparse:
            try:
                pos = os.lseek(src.fileno(), pos, os.SEEK_DATA)
                end = os.lseek(src.fileno(), pos, os.SEEK_HOLE)
            except OSError as exc:
                if exc.errno == errno.ENXIO:  # no more data
                    break
                if exc.errno not in (errno.EINVAL, errno.ENOTSUP):
                    raise
                sparse = False
        src.seek(pos)
        while pos < end:
            chunk = src.read(min(end - pos, len(zeros)))
            if not chunk:
                raise ValueError('HFS volume truncated while copying')
            if chunk != zeros:
                dst.seek(origin + pos)
                dst.write(chunk)
            pos += len(chunk)
    dst.truncate(origin + size)


def checksum(data):
    """Apple's driver checksum (pmBootCksum)"""
    s = 0
    for b in data:
        s = (s + b) & 0xFFFF
        s = ((s << 1) | (s >> 15)) & 0xFFFF
    return s or 0xFFFF


def entry(count, start, size, name, kind, status, boot=b''):
    e = struct.pack('>2sHIII32s32sIII', b'PM', 0, count, start, size,
                    name.encode(), kind.encode(), 0, size, status)
    if boot:		# pmLgBootStart, pmBootSize, pmBootAddr, ... pmBootCksum
        e += struct.pack('>IIIIIII', 0, len(boot), 0, 0, 0, 0, checksum(boot))
    return e.ljust(512, b'\0')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('hd', type=Path)
    ap.add_argument('driver', type=Path)
    ap.add_argument('out', type=Path)
    a = ap.parse_args()
    size = a.hd.stat().st_size
    with a.hd.open('rb') as vol:
        vol.seek(1024)
        if size % 512 or vol.read(2) != b'BD':
            ap.error('expected a whole HFS volume in 512-byte blocks')
    if a.out.exists() and (a.out.samefile(a.hd) or a.out.samefile(a.driver)):
        ap.error('output would overwrite an input file')
    code = bytearray(a.driver.read_bytes())
    if len(code) > DRV_BLOCKS * 512 or code.count(b'NUGSCSI0') != 1:
        ap.error('expected a Nugget SCSI driver that fits in the driver partition')
    vol_blocks = size // 512
    total = HFS_START + vol_blocks
    if total > 0xffffffff:
        ap.error('disk too large for the Apple partition map')
    i = code.index(b'NUGSCSI0') + 8
    if i + 8 > len(code):
        ap.error('truncated SCSI driver')
    code[i:i + 8] = struct.pack('>II', HFS_START, vol_blocks)
    code = bytes(code).ljust((len(code) + 511) & ~511, b'\0')

    ddm = struct.pack('>2sHIHHIH', b'ER', 512, total, 1, 1, 0, 1)
    ddm += struct.pack('>IHH', DRV_START, len(code) // 512, 1)
    disk = bytearray(ddm.ljust(512, b'\0'))
    disk += entry(3, 1, MAP_BLOCKS, 'Apple', 'Apple_partition_map', 0x37)
    disk += entry(3, DRV_START, DRV_BLOCKS, 'Macintosh', 'Apple_Driver', 0x7F, code)
    disk += entry(3, HFS_START, vol_blocks, 'Nugget HD', 'Apple_HFS', 0x37)
    disk = disk.ljust(DRV_START * 512, b'\0')
    disk += code.ljust(DRV_BLOCKS * 512, b'\0')
    with a.hd.open('rb', buffering=0) as vol, a.out.open('wb') as f:
        f.write(disk)
        copy_volume(vol, f, size)
    print('wrote %s: %d blocks, the driver %d bytes, the volume at block %d'
          % (a.out, total, len(code), HFS_START))


if __name__ == '__main__':
    main()
