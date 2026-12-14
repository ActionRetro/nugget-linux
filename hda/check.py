#!/usr/bin/env python3
"""Check the on-disk addresses used by the Mac ROM, SCSI driver and loader."""
import argparse
import struct
from pathlib import Path

SECTOR = 512
STAGE2 = 0x4000  # floppy/layout.h


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check(disk):
    size = disk.seek(0, 2)

    def read(block, count=1):
        require((block + count) * SECTOR <= size, 'truncated image')
        disk.seek(block * SECTOR)
        return disk.read(count * SECTOR)

    ddm = read(0)
    sig, block_size, blocks = struct.unpack_from('>2sHI', ddm)
    require((sig, block_size, blocks * SECTOR) == (b'ER', SECTOR, size),
            'invalid drive descriptor or image size')
    n, start, length, kind = struct.unpack_from('>HIHH', ddm, 16)
    require(n == 1 and kind == 1 and length, 'expected one Mac SCSI driver')

    # This is the layout written by mkhda.py. No gaps, overlapping partitions
    # or second data volume. /dev/hd0 must agree with the Mac driver's view.
    end = 1
    for i, expected in enumerate((b'Apple_partition_map', b'Apple_Driver', b'Apple_HFS'), 1):
        entry = read(i)
        count, base, span = struct.unpack_from('>III', entry, 4)
        require(entry[:2] == b'PM' and count == 3 and
                entry[48:80].rstrip(b'\0') == expected, 'invalid partition %d' % i)
        require(base == end and span and base + span <= blocks, 'invalid partition bounds')
        end = base + span
        if i == 2:
            require(base == start and span >= length, 'driver outside its partition')
            code = read(start, length)
            checksum = 0
            for byte in code:
                checksum = (checksum + byte) & 0xffff
                checksum = ((checksum << 1) | (checksum >> 15)) & 0xffff
            require(struct.unpack_from('>I', entry, 116)[0] == (checksum or 0xffff),
                    'Mac driver checksum mismatch')

    require(end == blocks, 'unmapped blocks after HFS')
    require(b'NUGSCSI0' + struct.pack('>II', base, span) in code,
            'driver and partition map disagree about HFS bounds')
    boot = read(base, 2)
    mdb = read(base + 2)
    require(boot[:2] == b'LK' and boot[6] == 0x44 and mdb[:2] == b'BD',
            'missing Mac boot blocks or HFS volume header')
    bitmap, _, count, unit, _, first = struct.unpack_from('>HHHIIH', mdb, 14)
    free = struct.unpack_from('>H', mdb, 34)[0]
    require(unit and unit % SECTOR == 0 and 0 < count and free <= count and
            3 <= bitmap and bitmap + (count + 4095) // 4096 <= first and
            count == (span - first - 2) * SECTOR // unit,
            'HFS allocation blocks do not match partition size')
    # An unmount may change the free count without updating the backup MDB.
    backup = read(end - 2)
    require(backup[:2] == b'BD' and backup[18:24] == mdb[18:24] and
            backup[28:30] == mdb[28:30], 'missing or inconsistent alternate HFS header')
    # boot.S branches over the two longs patched at bbEntry + 2.
    offset, length = struct.unpack_from('>II', boot, 0x8a + 2)
    # The Mac Device Manager uses a signed 32-bit byte position at boot.
    # Linux uses 64-bit offsets after the loader has read this payload.
    require(offset % SECTOR == 0 and length > STAGE2 and
            offset + length <= min(span * SECTOR, 1 << 31),
            'invalid Linux payload bounds')
    header = read(base + offset // SECTOR)
    require(header[:16] == b'MacPlusLinuxBoot', 'stage 2 missing at boot offset')
    return span * SECTOR


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('--size', type=int, help='expected HFS capacity in MiB')
    args = parser.parse_args()
    try:
        with args.image.open('rb') as disk:
            volume_size = check(disk)
        if args.size is not None:
            require(volume_size == args.size * 2**20, 'existing HFS volume has a different size')
    except (OSError, ValueError, struct.error) as error:
        parser.exit(1, '%s: %s\n' % (args.image, error))
    print('%s: Mac driver, boot blocks and one %g MiB HFS volume verified' %
          (args.image, volume_size / 2**20))
