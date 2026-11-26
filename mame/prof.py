"""Summarise mame/pcprof.txt against System.map-mame.
  prof.py [N]            flat profile, top N functions
  prof.py callers FUNC   for samples in FUNC: first kernel-text return addresses on the stack"""
import bisect, collections, sys
syms = []
for l in open('System.map-mame'):
    p = l.split()
    if len(p) >= 3 and p[1] in 'tTwW':
        syms.append((int(p[0], 16), p[2]))
syms.sort(); ks = [s[0] for s in syms]
textend = max(a for a, n in syms if n in ('_etext', '_einittext')) if any(n in ('_etext','_einittext') for a,n in syms) else 0x130000
def name(a):
    if a < 0x1000 or a >= 0x130000: return None
    i = bisect.bisect_right(ks, a) - 1
    return syms[i][1] if i >= 0 else None
rows = [l.split() for l in open('pcprof.txt')]
n = len(rows)
if len(sys.argv) > 2 and sys.argv[1] == 'callers':
    f = sys.argv[2]; c = collections.Counter(); m = 0
    for r in rows:
        if name(int(r[0], 16)) != f: continue
        m += 1
        chain = []
        for w in r[2:]:
            a = int(w, 16)
            if a & 1: continue
            nm = name(a)
            if nm and nm != f and nm not in chain: chain.append(nm)
            if len(chain) == 3: break
        c[' < '.join(chain)] += 1
    print(f"{f}: {m} samples")
    for k, v in c.most_common(15): print(f"{v*100/m:5.1f}% {k}")
else:
    c = collections.Counter(name(int(r[0], 16)) or '<user/rom>' for r in rows)
    for k, v in c.most_common(int(sys.argv[1]) if len(sys.argv) > 1 else 25):
        print(f"{v*100/n:5.1f}% {v:5} {k}")
