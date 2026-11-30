#!/usr/bin/env python3
"""After test/profile-test.sh ran in MAME: the ProFile image (argument 1)
should have its writes, at /dev/profile's block N = ProFile block 4096 + N,
each block 20 tag bytes then 512 of data. Argument 2: the root's busybox."""
import sys
img, bb = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read()
def data(n):
    o = (4096 + n) * 532
    return img[o:o + 532]
b1 = data(1)
print('block 1 at 488:', b1[20 + 488:20 + 488 + 15], 'tags', b1[:20] == bytes(20))
ok = b1[20 + 488:20 + 503] == b'Nugget-was-here'
ok &= data(10)[20:] + data(11)[20:] == bb[:1024]
print('blocks 10-11 = busybox[:1024]:', data(10)[20:] + data(11)[20:] == bb[:1024])
print('PASS' if ok else 'FAIL')
