"""montage.py OUT.pbm A.pbm B.pbm C.pbm D.pbm: 2x2 grid of 512x342 PBMs."""
import sys
def load(f):
    d = open(f, 'rb').read().split(b'\n', 2)[2]
    return [d[y*64:(y+1)*64] for y in range(342)]
fs = [load(f) for f in sys.argv[2:6]]
rows = []
for top in (0, 2):
    for y in range(342):
        rows.append(fs[top][y] + fs[top+1][y])
    rows.append(b'\xff' * 128)
open(sys.argv[1], 'wb').write(b'P4\n1024 %d\n' % len(rows) + b''.join(rows))
