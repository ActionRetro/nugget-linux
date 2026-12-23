#!/usr/bin/env python3
"""profile.py PCS [ELF]: ClassiCube's samples (Window_Nug.c's pcs.txt, from
the Mac) by function, most first -- the symbols from build/ClassiCube-040.elf
(the 68040's) through the container's nm."""
import subprocess, sys, bisect, os
pcs = sys.argv[1]
elf = sys.argv[2] if len(sys.argv) > 2 else 'build/ClassiCube-040.elf'
d = os.path.dirname(os.path.abspath(elf))
out = subprocess.run(['docker', 'run', '--rm', '-v', d + ':/b', 'macplus-build',
                      'm68k-linux-gnu-nm', '-n', '/b/' + os.path.basename(elf)],
                     capture_output=True, text=True).stdout
syms = []
for l in out.splitlines():
    p = l.split()
    if len(p) == 3 and p[1] in 'tTwW':
        syms.append((int(p[0], 16), p[2]))
addrs = [a for a, _ in syms]
by = {}
total = 0
base = 0
for l in open(pcs):
    if l.startswith('# map '):
        base = int(l.split()[2].split('-')[0], 16)
    if l.startswith('#'):
        print(l.strip())
        continue
    pc, n = l.split()
    pc, n = int(pc, 16), int(n)
    total += n
    off = pc - (base if addrs[0] < base else 0)	# (a PIE's: its base; else as linked)
    i = bisect.bisect_right(addrs, off) - 1
    name = syms[i][1] if i >= 0 and 0 <= off < addrs[-1] + 0x10000 else '(elsewhere: %x)' % pc
    by[name] = by.get(name, 0) + n
for name, n in sorted(by.items(), key=lambda x: -x[1])[:40]:
    print('%5.1f%%  %6d  %s' % (100.0 * n / total, n, name))
