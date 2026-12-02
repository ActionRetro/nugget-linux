#!/usr/bin/env python3
"""The Nugget penguin (floppy/icon.h, what the loader draws over the Happy
Mac) as Rez resources for the installer: its Finder icon ('ICN#' 128, with
'BNDL' 128, 'FREF' 128 and the signature resource 'NUGI' 0) and the
dialog's ('ICON' 128).

  mkicon.py ../floppy/icon.h > build/icon.r
"""
import re
import sys

src = open(sys.argv[1]).read()


def words(name):
    body = src[src.index(name):]
    body = body[:body.index('};')]
    w = [int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]{8})', body)]
    assert len(w) == 32, name
    return b''.join(v.to_bytes(4, 'big') for v in w)


def data(rtype, rid, b):
    lines = ['\t$"%s"' % b[i:i + 32].hex().upper() for i in range(0, len(b), 32)]
    return "data '%s' (%d) {\n%s\n};\n" % (rtype, rid, '\n'.join(lines))


icon, mask = words('icon_data'), words('icon_mask')
bndl = (b'NUGI' + (0).to_bytes(2, 'big') + (1).to_bytes(2, 'big') +      # signature, 2 types
        b'ICN#' + (0).to_bytes(2, 'big') + (0).to_bytes(2, 'big') + (128).to_bytes(2, 'big') +
        b'FREF' + (0).to_bytes(2, 'big') + (0).to_bytes(2, 'big') + (128).to_bytes(2, 'big'))
fref = b'APPL' + (0).to_bytes(2, 'big') + b'\0'
owner = bytes([16]) + b'Nugget Installer'
sys.stdout.write(data('ICN#', 128, icon + mask) + data('ICON', 128, icon) +
                 data('BNDL', 128, bndl) + data('FREF', 128, fref) + data('NUGI', 0, owner))
