#!/bin/bash
# Runs test/idle.sh's image in MAME with something on Serial A that sends
# "\r\nOK\r\n" every 0.3 s whether or not anyone listens (a modem that talks
# unasked), the kernel's messages on Serial B. Output in lisa/build/spew/.
set -e
cd "$(dirname "$0")/.."
O=$PWD/build/spew
secs=${1:-260}
rm -rf $O && mkdir -p $O && cp build/nugget-lisa.image $O/t.image
python3 -I -c "
import socket, time
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', 5550)); s.listen(1); c, _ = s.accept()
while True:
    try: c.sendall(b'\r\nOK\r\n')
    except OSError: break
    time.sleep(0.3)
" &
m=$!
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
trap 'kill $m $k 2>/dev/null' EXIT
sleep 1
(cd mame && LISA_PROFILE=$O/t.image ../../mame-src/lisa lisa210 -rompath ../../mame/roms \
  -video none -sound none -nothrottle -seconds_to_run $secs \
  -autoboot_script boot-linux.lua \
  -serial_a null_modem -bitb1 socket.127.0.0.1:5550 \
  -serial_b null_modem -bitb2 socket.127.0.0.1:5551 > $O/mame.log 2>&1)
LC_ALL=C tr -d '\r' < $O/console.log | LC_ALL=C grep -a -E -i "bus error|panic|oops|BUG" | head
python3 -I test/report.py $O/t.image
