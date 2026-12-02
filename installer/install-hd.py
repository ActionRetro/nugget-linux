#!/usr/bin/env python3
"""Install Nugget Linux on a Mac OS volume in a hard disk image (for emulators
and BlueSCSI), as Nugget Installer does on a Mac: holding L at startup then
boots Linux instead of Mac OS.

  install-hd.py --loader build/loader.bin --chooser build/chooser.bin
                --disk1 linux-plus-set.dsk [--disk2 linux-plus-set-2.dsk]
                --image disk.img [--partition N]

loader.bin and chooser.bin come from loader/build.sh (installer/build.sh);
the disks are the ordinary Nugget Linux boot floppies. The volume is the
first Apple_HFS partition of the disk's Apple partition map (or the Nth
entry). Into its System Folder go "Linux" (disk 1's "Linux" less the floppy
loader's 16 KB stage 2), "Linux 2" (disk 2's, as it is) and "NuggetLoader"
(loader.bin, told disk 1's build and disk 2 length, with the volume's
original boot blocks as resource 'NBBK' 128). The boot blocks keep Apple's
header and code and gain chooser.bin.

The volume is rewritten whole with machfs, which keeps files and folders but
not everything else (the desktop database is rebuilt, for instance): fine
for a test image, not for a disk with things on it that matter.
"""
import argparse
import struct

import machfs

BB_CODE = 0x8A
STAGE2_SIZE = 0x4000
S2_PART2_LEN = 32
S2_MAGIC = b'MacPlusLinuxBoot'
D2_MAGIC = b'MacPlusLinuxDsk2'
LOADER, IMAGE, IMAGE2 = 'NuggetLoader', 'Linux', 'Linux 2'


def partitions(disk):
    sbsig, blksize = struct.unpack('>HH', disk[:4])
    assert sbsig == 0x4552, 'no driver descriptor map (ER) in block 0'
    out = []
    for i in range(1, 64):
        e = disk[i * 512:(i + 1) * 512]
        if e[:2] != b'PM':
            break
        start, size = struct.unpack('>II', e[8:16])
        out.append((i, start, size, e[16:48].split(b'\0')[0].decode('mac_roman'),
                    e[48:80].split(b'\0')[0].decode('mac_roman')))
    return out


def system_folder(vol):
    """The path of the folder holding the System file."""
    def walk(folder, path):
        for name, obj in folder.items():
            if isinstance(obj, machfs.File) and name == 'System' and obj.type.upper() == b'ZSYS':
                return path
            if isinstance(obj, machfs.Folder):
                r = walk(obj, path + [name])
                if r is not None:
                    return r
        return None
    p = walk(vol, [])
    assert p is not None, 'no System file on the volume'
    return p


def rsrc_fork(bb):
    """A resource fork holding bb as 'NBBK' 128 (installer.c make_rsrc)."""
    data = struct.pack('>I', 1024) + bb
    mlen = 50
    hdr = struct.pack('>IIII', 256, 256 + len(data), len(data), mlen)
    m = hdr + struct.pack('>IHHHH', 0, 0, 0, 28, mlen)
    m += struct.pack('>h4shH', 0, b'NBBK', 0, 10)
    m += struct.pack('>hhI I', 128, -1, 0, 0)
    return hdr.ljust(256, b'\0') + data + m


def chooser_at(bb, chooser, slot):
    if bb[6] != 0x44 or bb[2] != 0x60 or bb[3] != 0:
        return 0
    off = 4 + struct.unpack('>h', bb[4:6])[0]
    if off < BB_CODE or off + slot > 1024:
        return 0
    return off if bb[off:off + slot - 2] == chooser[:slot - 2] else 0


def patch_bootblocks(bb, chooser):
    bb = bytearray(bb)
    assert bb[:2] == b'LK', 'no boot blocks (LK) on the volume'
    slot = chooser.find(bytes([len(LOADER)]) + LOADER.encode())
    assert slot > 2, 'chooser.bin: no name slot'
    if chooser_at(bb, chooser, slot):
        return bb, 'the chooser was there already'
    # Their own code (System 7) runs when the ROM calls the boot blocks:
    # bbVersion high byte 0x44, or both top bits set (newer ROMs).
    runs = bb[6] == 0x44 or (bb[6] & 0xC0) == 0xC0
    orig = 0
    if runs:
        assert bb[2] == 0x60, 'boot block entry is not a bra'
        disp = struct.unpack('>h', bb[4:6])[0] if bb[3] == 0 else struct.unpack('>b', bb[3:4])[0]
        orig = 4 + disp
    off = (1024 - len(chooser)) & ~1
    if not set(bb[off:]) <= {0xda, 0}:
        # No room after their code; if it never runs (System 6), it's ours.
        if runs:
            raise SystemExit('no free room at the end of the boot blocks (0x%x..0x3ff)' % off)
        off = BB_CODE
    code = bytearray(chooser)
    struct.pack_into('>H', code, slot - 2, orig)
    bb[off:off + len(code)] = code
    bb[2:6] = b'\x60\x00' + struct.pack('>h', off - 4)
    bb[6] = 0x44
    return bb, 'chooser at 0x%x in the boot blocks, then %s' % (
        off, 'their own code at 0x%x' % orig if orig else 'the ROM')


def floppy_file(path, name):
    v = machfs.Volume()
    v.read(open(path, 'rb').read())
    assert name in v, '%s: no "%s" file' % (path, name)
    return v[name].data


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--loader', required=True, help='loader.bin (loader/build.sh)')
    ap.add_argument('--chooser', required=True, help='chooser.bin (loader/build.sh)')
    ap.add_argument('--disk1', required=True, help='Nugget Linux disk 1 (raw .dsk)')
    ap.add_argument('--disk2', help='Nugget Linux disk 2, if there is one')
    ap.add_argument('--image', required=True, help='hard disk image, changed in place')
    ap.add_argument('--partition', type=int, help='partition map entry of the volume')
    a = ap.parse_args()

    linux = floppy_file(a.disk1, IMAGE)
    assert linux.startswith(S2_MAGIC), 'disk 1\'s "Linux" does not start with the floppy loader'
    part2_len, build_id = struct.unpack_from('>II', linux, S2_PART2_LEN)
    linux2 = None
    if part2_len:
        assert a.disk2, 'this disk 1 needs its disk 2 (--disk2)'
        linux2 = floppy_file(a.disk2, IMAGE2)
        assert linux2.startswith(D2_MAGIC), 'disk 2\'s "Linux 2" has no header'
        assert struct.unpack_from('>I', linux2, 16)[0] == build_id, 'disk 2 is not of disk 1\'s build'

    loader = bytearray(open(a.loader, 'rb').read())
    i = loader.find(S2_MAGIC, 512)
    assert i > 0, 'loader.bin: no stage 2'
    struct.pack_into('>II', loader, i + S2_PART2_LEN, part2_len, build_id)
    chooser = open(a.chooser, 'rb').read()

    disk = bytearray(open(a.image, 'rb').read())
    parts = partitions(disk)
    hfs = [p for p in parts if (a.partition is None and p[4] == 'Apple_HFS') or p[0] == a.partition]
    assert hfs, 'no such HFS partition'
    _, start, size, pname, ptype = hfs[0]
    vol_bytes = bytes(disk[start * 512:(start + size) * 512])
    vol = machfs.Volume()
    vol.read(vol_bytes)
    n = vol_bytes[1024 + 0x24]                     # drVN (machfs doesn't keep it)
    vol.name = vol_bytes[1024 + 0x25:1024 + 0x25 + n].decode('mac_roman')

    where = system_folder(vol)
    folder = vol
    for p in where:
        folder = folder[p]
    bb = vol_bytes[:1024]
    slot = chooser.find(bytes([len(LOADER)]) + LOADER.encode())
    orig = bb
    if chooser_at(bb, chooser, slot) and LOADER in folder:   # installed: keep its backup
        r = folder[LOADER].rsrc
        d0 = struct.unpack('>I', r[:4])[0]
        orig = r[d0 + 4:d0 + 4 + 1024]

    def file(data, ftype, rsrc=b''):
        f = machfs.File()
        f.type, f.creator = ftype, b'NUGL'
        f.data, f.rsrc = bytes(data), rsrc
        return f
    folder[LOADER] = file(loader, b'nlod', rsrc_fork(bytes(orig)))
    folder[IMAGE] = file(linux[STAGE2_SIZE:], b'BINA')
    if linux2:
        folder[IMAGE2] = file(linux2, b'BINA')
    elif IMAGE2 in folder:
        del folder[IMAGE2]

    bb, how = patch_bootblocks(bb, chooser)
    new = bytearray(vol.write(size=size * 512, align=512))
    new[:1024] = bb
    disk[start * 512:start * 512 + len(new)] = new
    open(a.image, 'wb').write(disk)
    print('%s: volume "%s" (partition "%s"): added %s to %s; %s'
          % (a.image, vol.name, pname, ', '.join([LOADER, IMAGE] + ([IMAGE2] if linux2 else [])),
             ':'.join([vol.name] + where), how))


if __name__ == '__main__':
    main()
