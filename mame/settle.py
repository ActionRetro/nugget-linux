"""settle.py T0 [GAP]: from fast shots (shot-fNNNNN.pbm, NNNNN = frame at 60/s),
the time from T0 (seconds) to the last screen change before a quiet GAP (s)."""
import glob, re, sys
t0 = float(sys.argv[1]); gap = float(sys.argv[2]) if len(sys.argv) > 2 else 1.0
shots = sorted((int(re.findall(r'\d+', f)[0]) / 60.0, f) for f in glob.glob('shot-f*.pbm'))
prev = None; last = None; first = None
for t, f in shots:
    d = open(f, 'rb').read()
    if prev is not None and d != prev and t >= t0:
        if last is not None and t - last > gap: break
        if first is None: first = t
        last = t
    prev = d
print('first change +%.3f s, settled +%.3f s' % ((first or t0) - t0, (last or t0) - t0))
