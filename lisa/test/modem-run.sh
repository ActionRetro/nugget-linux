#!/bin/bash
# Runs test/modem.sh's image (LISA_TEST=test/modem.sh lisa/make-lisa.sh) in
# the MAME built with lisa/mame-serial.patch, Serial A in a null modem to
# test/fakemodem.py, with a web server on 127.0.0.1:8080 for it to reach;
# checks the download. Output in lisa/build/modem/.
#   lisa/test/modem-run.sh [SECONDS] [more MAME options]
set -e
cd "$(dirname "$0")/.."
O=$PWD/build/modem
secs=${1:-300}; shift || true
rm -rf $O && mkdir -p $O/www && cp build/nugget-lisa.image $O/t.image
python3 -I - $O/www/t.bin <<'PY'
import random, sys
random.seed(1)
b = bytes(random.randrange(256) for _ in range(20000))
b += b'\r\nNO CARRIER\r\n' + b'x\r\nNO CARRIER (12:34:5x)\r\n' + bytes(range(256)) * 4
open(sys.argv[1], 'wb').write(b)
PY
python3 -I -m http.server 8080 --bind 127.0.0.1 --directory $O/www > $O/http.log 2>&1 &
w=$!
python3 -I test/fakemodem.py --port 5550 --log $O/modem.log &
m=$!
# Serial B: the kernel's messages, if built with LISA_SERCON=1 (console=ttyS1)
python3 -I -c "
import socket, sys
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', 5551)); s.listen(1); c, _ = s.accept()
f = open(sys.argv[1], 'wb')
while True:
    d = c.recv(4096)
    if not d: break
    f.write(d); f.flush()
" $O/console.log &
k=$!
trap 'kill $w $m $k 2>/dev/null' EXIT
sleep 1
(cd mame && LISA_PROFILE=$O/t.image ../../mame-src/lisa lisa210 -rompath ../../mame/roms \
  -video none -sound none -nothrottle -seconds_to_run $secs \
  -autoboot_script ${LUA:-boot-linux.lua} \
  -serial_a null_modem -bitb1 socket.127.0.0.1:5550 \
  -serial_b null_modem -bitb2 socket.127.0.0.1:5551 "$@" > $O/mame.log 2>&1)
[ -s $O/console.log ] && { echo "(the kernel's messages, Serial B: $O/console.log)"; tr -d '\r' < $O/console.log | tail -25; }
python3 -I test/report.py $O/t.image | tee $O/log.txt
python3 -I - $O <<'PY'
import sys
o = sys.argv[1]
img = open(o + '/t.image', 'rb').read()
want = open(o + '/www/t.bin', 'rb').read()
got = b''.join(img[b * 532 + 20:(b + 1) * 532] for b in range(4096 + 64, 4096 + 64 + len(want) // 512 + 1))
print('download: %s (%d bytes)' % ('right' if got[:len(want)] == want else 'WRONG', len(want)))
PY
