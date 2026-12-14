#!/usr/bin/env python3
"""
mkdisk.py OUT --boot PROGRAM [--load ADDR] [--size MB]: a SCSI disk for the
NeXT (Previous, a BlueSCSI): a NeXT disk label ("dlV3") in its first
block, and the boot program the ROM loads from it -- PROGRAM's bytes (a
flat binary, linked to run at ADDR) as an a.out, the ROM's simplest
format: its header (magic 0x0107, OMAGIC), then text; loaded at its entry.

The label (the ROM's 0x0100b8a8: "NeXT", "dlV2" or "dlV3"; dl_label_blkno
the block it was read from; a 16-bit sum with end-around carry over its
first 0x230 bytes, the last word the checksum) -- as Previous's
ditool/im.h has it, big-endian, packed:

  dl_version[4] dl_label_blkno dl_size dl_label[24] dl_flags dl_tag
  disktab: d_name[24] d_type[24] d_secsize d_ntracks d_nsectors
     d_ncylinders d_rpm (32 bits); d_front d_back d_ngroups d_ag_size
     d_ag_alts d_ag_off (16); d_boot0_blkno[2] (32); d_bootfile[24]
     d_hostname[32] d_rootpartition d_rwpartition; 8 partitions of 46
  dl_v3_checksum (at 0x22e)

With --kernel (next/boot's booter as the boot program): the kernel's
binary, raw, at KERNEL_AT (1 MB in), for the booter to read itself; the
booter's header ("NUGB", then its sector, size, _stext and _end) filled in.
"""
import argparse
import struct

SEC = 512			# (the disk's blocks: a BlueSCSI's)
DSEC = 1024			# (the label's sectors: NeXT's DEV_BSIZE)
BOOT_AT = 32			# the boot program, in the label's sectors
KERNEL_AT = 2048		# the kernel (--kernel), in the disk's sectors


def checksum(b):
    s = 0
    for i in range(0, len(b), 2):
        s += (b[i] << 8) | b[i + 1]
        if s >= 0x10000:
            s = s - 0x10000 + 1
    return s & 0xffff


def label(nsec):
    d = bytearray()
    d += b'dlV3' + struct.pack('>ii', 0, nsec * SEC // DSEC)
    d += b'Nugget Linux'.ljust(24, b'\0') + struct.pack('>II', 0, 0)
    d += b'Nugget'.ljust(24, b'\0') + b'fixed_rw_scsi'.ljust(24, b'\0')
    ntracks, nsectors = 1, 32
    ncyl = nsec * SEC // DSEC // (ntracks * nsectors)
    d += struct.pack('>iiiii', DSEC, ntracks, nsectors, ncyl, 3600)
    d += struct.pack('>hhhhhh', 0, 0, 0, 0, 0, 0)
    d += struct.pack('>ii', BOOT_AT, -1)
    d += b'sdmach'.ljust(24, b'\0') + b'nugget'.ljust(32, b'\0') + b'ab'
    for i in range(8):		# (none yet: base -1)
        d += struct.pack('>iihhHhhBB', -1, -1, 8192, 1024, ord('t'), 16, 4096, 10, 0)
        d += b'\0' * 16 + b'\0' * 10
    assert len(d) == 0x22e, hex(len(d))
    d += b'\0\0'
    d[0x22e:0x230] = struct.pack('>H', checksum(bytes(d)))
    return bytes(d)


def aout(prog, load):
    hdr = struct.pack('>IIIIIIII', (135 << 16) | 0x0107, len(prog), 0, 0, 0, load, 0, 0)
    return hdr + prog


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--boot', required=True)
    ap.add_argument('--load', default='0x04380000')
    ap.add_argument('--size', type=int, default=64, help='MB')
    ap.add_argument('--kernel', help="the kernel's binary, for the booter")
    ap.add_argument('--stext', default='0x1000')
    ap.add_argument('--end', default='0')
    a = ap.parse_args()
    nsec = a.size * 1024 * 1024 // SEC
    img = bytearray(nsec * SEC)
    lb = label(nsec)
    img[0:len(lb)] = lb
    boot = bytearray(open(a.boot, 'rb').read())
    if a.kernel:
        k = open(a.kernel, 'rb').read()
        h = boot.find(b'NUGB')
        assert h > 0, 'no NUGB header in the booter'
        struct.pack_into('>IIII', boot, h + 4, KERNEL_AT, len(k), int(a.stext, 0), int(a.end, 0))
        img[KERNEL_AT * SEC:KERNEL_AT * SEC + len(k)] = k
        print('the kernel: %d bytes at sector %d' % (len(k), KERNEL_AT))
    prog = aout(bytes(boot), int(a.load, 0))
    at = BOOT_AT * DSEC
    img[at:at + len(prog)] = prog
    open(a.out, 'wb').write(img)
    print('%s: %d MB, the boot program (%d bytes) at byte %d' % (a.out, a.size, len(prog), at))


if __name__ == '__main__':
    main()
