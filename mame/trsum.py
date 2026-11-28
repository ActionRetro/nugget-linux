"""Total an MAME instruction trace (tick.tr) by kernel function, with a rough
68000 cycle estimate per instruction class."""
import bisect, collections, re, sys
syms = []
for l in open('System.map-mame'):
    p = l.split()
    if len(p) >= 3 and p[1] in 'tTwW': syms.append((int(p[0], 16), p[2]))
syms.sort(); ks = [s[0] for s in syms]
ETEXT = max([a for a, n in syms if n in ('_etext', '__init_begin')] or [0x130000])
def fn(a):
    i = bisect.bisect_right(ks, a) - 1
    return syms[i][1] if i >= 0 and a < ETEXT else "<other>"
def cyc(m):
    m = m.lower()
    if m.startswith('div'): return 140
    if m.startswith('mul'): return 70
    if m.startswith('movem'): return 60
    if m.startswith(('jsr', 'bsr', 'rts', 'rte', 'trap', 'link', 'unlk')): return 18
    if m.startswith(('lsl', 'lsr', 'asl', 'asr', 'rol', 'ror', 'roxl', 'roxr')): return 14
    return 10
def main():
    ins = collections.Counter(); cy = collections.Counter(); n = 0
    for l in open('tick.tr'):
        m = re.match(r'\s*([0-9A-F]+): (\S+)', l)
        if not m: continue
        a = int(m.group(1), 16); f = fn(a); n += 1
        ins[f] += 1; cy[f] += cyc(m.group(2))
    tot = sum(cy.values())
    print(f"{n} instructions, ~{tot} cycles in trace")
    for f, c in cy.most_common(int(sys.argv[1]) if len(sys.argv) > 1 else 30):
        print(f"{c*100/tot:5.1f}% {ins[f]:6} ins {f}")
if __name__ == "__main__":
    main()
