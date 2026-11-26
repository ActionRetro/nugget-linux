"""For calls into the given helper functions in tick.tr, count call sites (the
caller function) and the cost (instructions until the matching rts)."""
import re, sys, collections
from trsum import fn, cyc
targets = set(sys.argv[1:])
lines = []
for l in open('tick.tr'):
    m = re.match(r'\s*([0-9A-F]+): (\S+)', l)
    if m: lines.append((int(m.group(1), 16), m.group(2).lower()))
calls = collections.Counter(); cost = collections.Counter()
i = 0
while i < len(lines) - 1:
    a, mn = lines[i]
    if mn.startswith(('jsr', 'bsr', 'jbsr')):
        t = fn(lines[i + 1][0])
        if t in targets:
            caller = fn(a); depth = 0; c = 0; j = i + 1
            while j < len(lines):
                c += cyc(lines[j][1])
                if lines[j][1].startswith(('jsr', 'bsr')): depth += 1
                elif lines[j][1].startswith('rts'):
                    if depth == 0: break
                    depth -= 1
                j += 1
            calls[(t, caller)] += 1; cost[(t, caller)] += c
    i += 1
tot = sum(cyc(m) for _, m in lines)
for k, v in cost.most_common(25):
    print(f"{v*100/tot:5.1f}% {calls[k]:4}x {k[0]:12} from {k[1]}")
