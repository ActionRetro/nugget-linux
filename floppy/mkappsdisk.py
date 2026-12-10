#!/usr/bin/env python3
"""The Plus's apps floppies: the desktop's apps and games (the SDK's, built
by make-floppy.sh into build/apps), in an Applications or a Games folder
on an 800K Mac (HFS) disk -- as the Lisa's are on its ProFile. Each is an
application of type APPL and creator NUGL, which is how nugdesk tells
them from a Mac application (MacPaint's, say) that Linux can't run. (One
disk each now: together they no longer fit one floppy. The desktop takes
apps from both drives' disks, each run from its own.)

  mkappsdisk.py build/apps nugget-plus-apps.dsk Applications Apps
  mkappsdisk.py build/apps nugget-plus-games.dsk Games Games
  (FOLDER, VOLUME: what's on it, its name; both, as one disk: none)
  writes the .dsk (raw) and the .image (DiskCopy 4.2), for either drive
  NOFLOPPY="A:B": those left off (a trial's, on the hard disk only)
"""
import os
import sys
import time

import machfs

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))	# (-I leaves it out)
from mkfloppy import DISK, dc42  # noqa: E402


def main():
    src, out = sys.argv[1], sys.argv[2]
    folders = [sys.argv[3]] if len(sys.argv) > 3 else ['Applications', 'Games']
    vol = machfs.Volume()
    vol.name = sys.argv[4] if len(sys.argv) > 4 else 'Apps'	# (one line under its icon on the Plus)
    vol.crdate = vol.mddate = int(time.time()) + 2082844800
    total = 0
    for folder in folders:
        d = os.path.join(src, folder)
        if not os.path.isdir(d):
            continue
        f = machfs.Folder()
        skip = [n for n in os.environ.get('NOFLOPPY', '').split(':') if n]
        for name in sorted(os.listdir(d)):
            if name in skip:
                continue
            data = open(os.path.join(d, name), 'rb').read()
            app = machfs.File()
            app.type, app.creator = b'APPL', b'NUGL'
            app.data = data
            f[name] = app
            total += len(data)
        vol[folder] = f
    disk = vol.write(size=DISK, align=512, desktopdb=False, bootable=False)
    open(out, 'wb').write(disk)
    open(out[:-4] + '.image', 'wb').write(dc42(bytes(disk), vol.name.encode()))
    print('wrote %s: %d KB of %s, %d KB free' % (out, total // 1024, ' and '.join(folders).lower(),
                                               (DISK - total) // 1024))


if __name__ == '__main__':
    main()
