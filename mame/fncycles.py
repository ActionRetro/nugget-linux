"""fncycles.py FUNC...: MAME debugger commands (stdout) that log, for each
kernel function, the cycles from its entry to each return (rts) in it:
"F<name> <cycles>" in error.log. Not for functions that sleep or recurse.
Needs System.map-set and the vmlinux disassembly in vmlinux.dis."""
import re, sys
syms = {}
order = []
for l in open('System.map-set'):
    p = l.split()
    if len(p) == 3 and p[1] in 'tT':
        syms[p[2]] = int(p[0], 16); order.append(int(p[0], 16))
order.sort()
dis = open('vmlinux.dis').read().splitlines()
for i, f in enumerate(sys.argv[1:]):
    a = syms[f]
    end = next(x for x in order if x > a)
    rts = [int(m.group(1), 16) for l in dis
           for m in [re.match(r'\s*([0-9a-f]+):\s+4e75\s+rts', l)] if m and a <= int(m.group(1), 16) < end]
    t = 'temp%d' % (i + 1)
    print('bpset %x,1,{%s=totalcycles; g}' % (a, t))
    for r in rts:
        print('bpset %x,1,{logerror "F%s %%d\\n",totalcycles-%s; g}' % (r, f, t))
print('g')
