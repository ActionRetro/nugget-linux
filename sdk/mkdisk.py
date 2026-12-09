#!/usr/bin/env python3
"""sdk/mkdisk.py: your apps on an 800K Mac (HFS) floppy image, for a Floppy
Emu, a real floppy (written with any Mac disk tool), or an emulator.

  sdk/mkdisk.py OUT.dsk [--name VOLUME] [--games] APP...

Each APP (built by sdk/build.sh) goes in an Applications folder (--games:
a Games folder), as type APPL, creator NUGL: how the desktop knows a
Nugget app from a Mac one it can't run. Writes OUT.dsk (raw) and OUT.image
(DiskCopy 4.2, which the Floppy Emu and most Mac tools take too). Put the
disk in either drive: double-click its icon, then the app. On a hard disk,
drag the app into the Nugget HD's Applications or Games folder, and it's in
the Apps menu from then on.

Needs Python 3 with machfs: python3 -m venv .venv && .venv/bin/pip install machfs
"""
import argparse
import os
import sys
import time

try:
    import machfs
except ImportError:
    sys.exit('mkdisk.py: needs machfs (python3 -m pip install machfs)')

DISK = 800 * 1024


def dc42(data, name):
    """a DiskCopy 4.2 image of an 800K disk's bytes"""
    chk = 0
    for i in range(0, len(data), 2):
        chk = (chk + (data[i] << 8 | data[i + 1])) & 0xffffffff
        chk = (chk >> 1 | chk << 31) & 0xffffffff
    name = name[:63]
    hdr = bytes([len(name)]) + name + bytes(63 - len(name))
    hdr += len(data).to_bytes(4, 'big') + (0).to_bytes(4, 'big')
    hdr += chk.to_bytes(4, 'big') + (0).to_bytes(4, 'big')
    hdr += bytes([1, 0x22]) + (0x0100).to_bytes(2, 'big')	# (800K GCR, its format; private)
    return hdr + bytes(data)


def main():
    ap = argparse.ArgumentParser(description='Nugget apps on an 800K HFS floppy image')
    ap.add_argument('out', help='the image to write: NAME.dsk (and NAME.image)')
    ap.add_argument('apps', nargs='+', help='apps built by sdk/build.sh')
    ap.add_argument('--name', default='My Apps', help='the disk\'s name (keep it short)')
    ap.add_argument('--games', action='store_true', help='a Games folder, not Applications')
    a = ap.parse_args()
    if not a.out.endswith('.dsk'):
        sys.exit('mkdisk.py: the image\'s name should end in .dsk')
    vol = machfs.Volume()
    vol.name = a.name
    vol.crdate = vol.mddate = int(time.time()) + 2082844800	# (the Mac's epoch: 1904)
    folder = machfs.Folder()
    total = 0
    for path in a.apps:
        data = open(path, 'rb').read()
        if not data.endswith(b'NUGAPP1\n'):
            sys.exit('mkdisk.py: %s: not an app built by sdk/build.sh' % path)
        f = machfs.File()
        f.type, f.creator = b'APPL', b'NUGL'
        f.data = data
        name = os.path.basename(path)
        if len(name) > 31:
            sys.exit('mkdisk.py: %s: a Mac name is 31 characters at most' % name)
        folder[name] = f
        total += len(data)
    vol['Games' if a.games else 'Applications'] = folder
    disk = vol.write(size=DISK, align=512, desktopdb=False, bootable=False)
    open(a.out, 'wb').write(disk)
    open(a.out[:-4] + '.image', 'wb').write(dc42(bytes(disk), a.name.encode('mac_roman')))
    print('wrote %s and %s: %d app(s), %d KB, %d KB free' %
          (a.out, a.out[:-4] + '.image', len(a.apps), total // 1024, (DISK - total) // 1024))


if __name__ == '__main__':
    main()
