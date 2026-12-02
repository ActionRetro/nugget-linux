#!/usr/bin/env python3
"""The ProFile's files (pfs.c's format) in a ProFile image (argument 1): the
tree, and log.txt (test/pfs.sh's) if it's there.
  pfs-check.py IMAGE [NAME OUT]: and the file NAME (anywhere) copied to OUT"""
import struct, sys
img = open(sys.argv[1], 'rb').read()
FIRST, NB = 4096, len(img) // 532
def blk(n):
    o = (FIRST + n) * 532 + 20
    return img[o:o + 512]
sb = blk(0)
if sb[:7] != b'NUGPFS1':
    sys.exit('no pfs filesystem')
nblocks, gen, mapb, root = struct.unpack('>IIHH', sb[8:20])
name = sb[20:52].split(b'\0')[0].decode()
fat = b''.join(blk(1 + i) for i in range(mapb))
nxt = lambda b: struct.unpack('>H', fat[b * 2:b * 2 + 2])[0]
free = sum(1 for b in range(nblocks) if nxt(b) == 0)
print(f'{name}: {nblocks} blocks, gen {gen}, {free} free')
def chain(b):
    while b and b < 0xfffe:
        yield b
        b = nxt(b)
def data(first, size):
    return b''.join(blk(b) for b in chain(first))[:size]
def walk(first, ind, out):
    for b in chain(first):
        d = blk(b)
        for i in range(8):
            e = d[i * 64:(i + 1) * 64]
            if not e[0]:
                continue
            n = e[:48].split(b'\0')[0].decode(errors='replace')
            size, f, mode = struct.unpack('>IHH', e[48:56])
            k = chr(e[56])
            print(f'{ind}{k} {size:8} {oct(mode)} {n}')
            if k == 'd':
                walk(f, ind + '  ', out)
            else:
                files[n] = (f, size)
                if n == 'log.txt':
                    out.append(data(f, size))
logs = []
files = {}
walk(root, '  ', logs)
if len(sys.argv) > 3:
    f, size = files[sys.argv[2]]
    open(sys.argv[3], 'wb').write(data(f, size))
for l in logs:
    print('--- log.txt ---')
    print(l.decode(errors='replace'))
