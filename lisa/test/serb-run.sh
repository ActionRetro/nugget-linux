#!/bin/bash
# Runs the image built (LISA_TEST=... lisa/make-lisa.sh) in the MAME built
# with lisa/mame-serial.patch, with what comes out of Serial B (a test's
# report: > /dev/ttyS1; the kernel's messages with LISA_SERCON=1) kept in
# lisa/build/serb/serb.log. LISA_SHOTS as for MAME.
#   lisa/test/serb-run.sh [SECONDS] [more MAME options]
set -e
cd "$(dirname "$0")/.."
O=$PWD/build/serb
secs=${1:-300}; shift || true
rm -rf $O && mkdir -p $O && cp build/nugget-lisa.image $O/t.image
python3 -I -c "
import socket, sys
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', 5551)); s.listen(1); c, _ = s.accept()
f = open(sys.argv[1], 'wb')
while True:
    d = c.recv(4096)
    if not d: break
    f.write(d); f.flush()
" $O/serb.log &
k=$!
trap 'kill $k 2>/dev/null' EXIT
sleep 1
(cd mame && LISA_PROFILE=$O/t.image ../../mame-src/lisa lisa210 -rompath ../../mame/roms \
  -video none -sound none -nothrottle -seconds_to_run $secs \
  -autoboot_script ${LUA:-boot-linux.lua} \
  -serial_b null_modem -bitb socket.127.0.0.1:5551 "$@" > $O/mame.log 2>&1)
LC_ALL=C tr -d '\r' < $O/serb.log > $O/serb.txt
echo "Serial B: $O/serb.txt ($(wc -l < $O/serb.txt) lines)"
