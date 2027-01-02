#!/usr/bin/env python3
"""Exercise the last HFS allocation block in a disposable MAME test copy."""
import struct
import sys


def prepare(disk):
    # Read the Apple_HFS entry checked by check.py. The allocation pointer
    # is only a hint: libhfs backtracks to the beginning of a free run.
    # Reserve the preceding block in this copy to stop it backtracking.
    disk.seek(3 * 512 + 8)
    base = int.from_bytes(disk.read(4), 'big') * 512
    disk.seek(base + 1024)
    mdb = bytearray(disk.read(512))
    bitmap, _, count, unit, _, first = struct.unpack_from('>HHHIIH', mdb, 14)
    free = struct.unpack_from('>H', mdb, 34)[0]
    target = count - 1
    start = base + bitmap * 512
    disk.seek(start)
    bits = bytearray(disk.read((count + 7) // 8))
    if not free or bits[target // 8] & (0x80 >> (target % 8)):
        sys.exit('last block already in use, run the test on a fresh image')
    index, bit = divmod(target - 1, 8)
    mask = 0x80 >> bit
    if not bits[index] & mask:
        bits[index] |= mask
        disk.seek(start)
        disk.write(bits)
        free -= 1
    struct.pack_into('>H', mdb, 16, target)
    struct.pack_into('>H', mdb, 34, free)
    disk.seek(base + 1024)
    disk.write(mdb)
    return base + first * 512 + target * unit


if __name__ == '__main__':
    if len(sys.argv) == 2:
        with open(sys.argv[1], 'r+b') as disk:
            print(prepare(disk))
    else:
        path, offset, token = sys.argv[1:]
        with open(path, 'rb') as disk:
            disk.seek(int(offset))
            if disk.read(len(token)) != token.encode('ascii'):
                sys.exit('missing saved data at byte %s of the SCSI disk' % offset)
