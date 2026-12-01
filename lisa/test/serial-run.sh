#!/bin/bash
# Runs test/serial.sh's image (LISA_TEST=test/serial.sh lisa/make-lisa.sh)
# in a MAME built with lisa/mame-serial.patch (../mame-src/lisa: see
# NOTES.md), each serial port a null modem to test/serial-host.py, and
# checks what each side got. Output in lisa/build/serial/.
#   lisa/test/serial-run.sh [SECONDS] [more MAME options]
set -e
cd "$(dirname "$0")/.."
O=$PWD/build/serial
secs=${1:-360}; shift || true
rm -rf $O && mkdir -p $O && cp build/nugget-lisa.image $O/t.image
cp -r test/serial-cfg $O/cfg		# (MAME rewrites its cfg)
python3 -I test/serial-host.py $O > $O/host.log 2>&1 &
h=$!
trap 'kill $h 2>/dev/null' EXIT
sleep 1
(cd mame && LISA_PROFILE=$O/t.image ../../mame-src/lisa lisa210 -rompath ../../mame/roms \
  -video none -sound none -nothrottle -seconds_to_run $secs -cfg_directory $O/cfg \
  -autoboot_script ${LUA:-boot-linux.lua} \
  -serial_a null_modem -bitb1 socket.127.0.0.1:5550 \
  -serial_b null_modem -bitb2 socket.127.0.0.1:5551 "$@" > $O/mame.log 2>&1)
python3 -I test/report.py $O/t.image > $O/log.txt
cat $O/host.log
grep -a -E 'microcom|Serial A' $O/log.txt | tail -5
python3 -I - $O <<'PY'
import sys
o = sys.argv[1]
log = open(o + '/log.txt', 'rb').read().decode('latin1')
want = b''.join(b'line %04d abcdefghijklmnopqrstuvwxyz0123456789\n' % i for i in range(100))[:3000]
for p in '01':
    a = log.index('ttyS%s: in\n' % p) + len('ttyS%s: in\n' % p)
    got = log[a:log.index('ttyS%s: out' % p)].encode('latin1')
    print('ttyS%s in: %d bytes, %s' % (p, len(got), 'right' if got == want else 'WRONG'))
    back = open('%s/serial-rx%s.bin' % (o, p), 'rb').read()
    print('ttyS%s out: %d bytes back' % (p, len(back)))
PY
