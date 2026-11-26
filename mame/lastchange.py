import glob, re, sys
shots = sorted((int(re.findall(r'\d+', f)[0]), f) for f in glob.glob('shot-*.pbm'))
prev = None; changes = []
for t, f in shots:
    d = open(f, 'rb').read()
    if prev is not None and d != prev: changes.append(t)
    prev = d
print('changes', changes)
