#!/usr/bin/env python3
"""A floppy for the desktop's files (an 880 KB .adf), in pfs's format
(lisa/pfs.c), with the FILEs (folders, with what's in them) on it.

  mkapps.py OUT.adf NAME [FILE...]
  mkapps.py OUT.hdf:FROM:BLOCKS NAME [FILE...]    a partition of a disk
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'lisa'))
import mklisa  # noqa: E402

out, name, files = sys.argv[1], sys.argv[2], sys.argv[3:]
if ':' in out:
    out, at, nb = out.rsplit(':', 2)
    d = mklisa.pfs(files, int(nb), name.encode())
    assert len(d) <= int(nb) * 512
    with open(out, 'r+b') as f:
        f.seek(int(at) * 512)
        f.write(d)
else:
    d = mklisa.pfs(files, 1760, name.encode())
    with open(out, 'wb') as f:
        f.write(d)
print('%s: %s' % (out, ' '.join(os.path.basename(f) for f in files)))
