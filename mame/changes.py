"""changes.py T0: each fast-shot change after T0: time, and the changed area."""
import glob, re, sys
t0 = float(sys.argv[1])
shots = sorted((int(re.findall(r'\d+', f)[0]) / 60.0, f) for f in glob.glob('shot-f*.pbm'))
prev = None
for t, f in shots:
    d = open(f, 'rb').read()[11:]
    if prev is not None and d != prev and t >= t0 - 0.05:
        diff = [i for i in range(len(d)) if d[i] != prev[i]]
        ys = [i // 64 for i in diff]; xs = [(i % 64) * 8 for i in diff]
        print('+%.3f  %5d bytes  x %3d-%3d  y %3d-%3d' % (t - t0, len(diff), min(xs), max(xs) + 7, min(ys), max(ys)))
    prev = d
