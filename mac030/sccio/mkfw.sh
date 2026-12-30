#!/bin/sh
# mkfw.sh: sccio.s assembled (cc65's ca65, ld65: Homebrew's) into the
# kernel's copy of it, drivers/tty/serial/nugsccio_fw.h
set -e
cd "$(dirname "$0")"
T=$(mktemp -d)
ca65 sccio.s -o $T/sccio.o
ld65 -C sccio.cfg -o $T/sccio.bin $T/sccio.o
python3 -I - $T/sccio.bin ../../src/linux/drivers/tty/serial/nugsccio_fw.h <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
assert len(b) == 2048
with open(sys.argv[2], 'w') as f:
    f.write('/* SPDX-License-Identifier: GPL-2.0 */\n')
    f.write('/* the SCC IOP\'s firmware: mac030/sccio/sccio.s, made by mkfw.sh -- 2 KB at $7800 */\n')
    f.write('static const u8 nugsccio_fw[2048] = {\n')
    for i in range(0, 2048, 16):
        f.write('\t' + ', '.join('0x%02x' % c for c in b[i:i + 16]) + ',\n')
    f.write('};\n')
PY
rm -r $T
