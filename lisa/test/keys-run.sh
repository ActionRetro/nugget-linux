#!/bin/bash
# Runs test/microcom.sh's image in MAME with keys typed (mame/keys.lua:
# LISA_KEYS at LISA_KEYS_AT) and Serial A to a logger: each byte that
# arrives, in hex, to lisa/build/keys/serial.log
set -e
cd "$(dirname "$0")/.."
O=$PWD/build/keys
rm -rf $O && mkdir -p $O && cp build/nugget-lisa.image $O/t.image
python3 -I -c "
import socket, sys, time
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', 5550)); s.listen(1); c, _ = s.accept()
f = open(sys.argv[1], 'w')
while True:
    d = c.recv(64)
    if not d: break
    f.write(' '.join('%02x' % b for b in d) + '  ' + repr(d) + '\n'); f.flush()
" $O/serial.log &
m=$!
trap 'kill $m 2>/dev/null' EXIT
sleep 1
(cd mame && LISA_PROFILE=$O/t.image LISA_KEYS="${LISA_KEYS:-ATI{ENTER\}}" LISA_KEYS_AT=${LISA_KEYS_AT:-110} \
  ../../mame-src/lisa lisa210 -rompath ../../mame/roms -video none -sound none -nothrottle \
  -seconds_to_run ${1:-140} -autoboot_script keys.lua \
  -serial_a null_modem -bitb1 socket.127.0.0.1:5550 > $O/mame.log 2>&1)
grep keys $O/mame.log; cat $O/serial.log
