"""Summarise a /proc/pcprof dump (lines "pid comm u|k pc offset sysno").
  profsum.py FILE [N]
Kernel PCs are named from System.map-set, user offsets from <comm>.syms
(nm -n of the program's .gdb) when there is one."""
import bisect, collections, os, sys
def load(f):
    s = []
    for l in open(f):
        p = l.split()
        if len(p) == 3 and p[1] in 'tTwW' and not p[2].startswith('.L'): s.append((int(p[0], 16), p[2]))
    s.sort(); return s, [a for a, _ in s]
def name(S, a):
    i = bisect.bisect_right(S[1], a) - 1
    return S[0][i][1] if i >= 0 else '?'
K = load('System.map-set'); U = {}
N = int(sys.argv[2]) if len(sys.argv) > 2 else 12
tot = collections.Counter(); fn = collections.defaultdict(collections.Counter)
for l in open(sys.argv[1], encoding='latin1'):
    p = l.split()
    if len(p) != 6 or p[2] not in ('u', 'k'): continue
    try: who, mode, pc, off, nr = p[1], p[2], int(p[3], 16), int(p[4], 16), p[5]
    except ValueError: continue
    if mode == 'k':
        tot[(who, 'kernel')] += 1; fn[(who, 'kernel')][(name(K, pc), nr)] += 1
    else:
        if who not in U:
            U[who] = load(who + '.syms') if os.path.exists(who + '.syms') else None
        tot[(who, 'user')] += 1
        fn[(who, 'user')][name(U[who], off) if U[who] else hex(off)] += 1
n = sum(tot.values())
print(f"{n} samples")
for k, v in tot.most_common():
    print(f"\n{v*100/n:5.1f}% {k[0]} {k[1]}")
    for f, c in fn[k].most_common(N):
        print(f"   {c*100/n:5.1f}% {f if isinstance(f, str) else f[0] + ' (sys ' + f[1] + ')'}")
