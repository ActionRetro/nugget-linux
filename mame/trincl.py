"""Inclusive cost per function in tick.tr: follows jsr/bsr and rts to keep a
call stack; each instruction's estimated cycles go to every function on the stack."""
import bisect, collections, re, sys
sys.path.insert(0, '.')
from trsum import fn, cyc   # noqa
stack = []; incl = collections.Counter(); tot = 0; prev_call = False; prev_fn = None
for l in open('tick.tr'):
    m = re.match(r'\s*([0-9A-F]+): (\S+)', l)
    if not m: continue
    a = int(m.group(1), 16); f = fn(a); mn = m.group(2).lower(); c = cyc(mn); tot += c
    if prev_call: stack.append(f)
    if not stack: stack.append(f)
    for g in set(stack): incl[g] += c
    prev_call = mn.startswith(('jsr', 'bsr'))
    if mn.startswith('rts') and len(stack) > 1: stack.pop()
for f, c in incl.most_common(int(sys.argv[1]) if len(sys.argv) > 1 else 30):
    print(f"{c*100/tot:5.1f}% {f}")
